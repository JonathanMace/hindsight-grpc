/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "server.h"

#include <iostream>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <atomic>

#include "topology.h"

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>
#include <json.hpp>

extern "C" {
  #include "hindsight.h"
}

#include "hindsightgrpc.grpc.pb.h"

using grpc::Server;
using grpc::ServerAsyncResponseWriter;
using grpc::ServerBuilder;
using grpc::ServerCompletionQueue;
using grpc::ServerContext;
using grpc::Status;
using grpc::Channel;
using grpc::ClientAsyncResponseReader;
using grpc::ClientContext;
using grpc::CompletionQueue;
using grpc::Status;
using hindsightgrpc::HindsightGRPC;
using hindsightgrpc::ExecRequest;
using hindsightgrpc::ExecReply;
using json = nlohmann::json;

// Use to enable or disable hindsight
bool hindsight_enabled = true;
// #define HINDSIGHT(x) {x}
// #define HINDSIGHT(x) if{}
#define HINDSIGHT(x) {if (hindsight_enabled) {x}}

// #define HINDSIGHT_LOG(x) {}
#define HINDSIGHT_LOG(x) HINDSIGHT(hindsight_log(x);)

namespace hindsightgrpc {

void set_hindsight_status(bool is_enabled) {
  hindsight_enabled = is_enabled;
}

ServerImpl::ServerImpl(ServiceConfig config, std::map<std::string, AddressInfo> addresses, bool nocompute) :
 alive(true), clients(), config(config), addresses(addresses), nocompute_(nocompute) {}

ServerImpl::~ServerImpl() {
  Shutdown();
}

void hindsight_log(std::string message) {
  hindsight_tracepoint((char*) message.c_str(), message.length()+1);
}

void ServerImpl::Run(int nhandlers) {
  AddressInfo info = addresses[config.Name()];

  HINDSIGHT(
    HindsightConfig cfg = hindsight_load_config(config.Name().c_str());
    // Manually override the cfg.address for breadcrumbs
    std::string breadcrumb = info.hostname + ":" + info.agent_port;

    cfg.address = (char*) malloc(sizeof(char) * (breadcrumb.size() + 1));
    breadcrumb.copy(cfg.address, breadcrumb.size());
    cfg.address[breadcrumb.size()] = '\0';

    hindsight_init_with_config(config.Name().c_str(), cfg);
  )

  std::string server_address(info.deploy_addr + ":" + info.port);

  // Build the gRPC server
  ServerBuilder builder;
  builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
  builder.RegisterService(&service_);
  for (int i = 0; i < nhandlers; i++) {
    cqs.push_back(builder.AddCompletionQueue());
  }
  server_ = builder.BuildAndStart();
  std::cout << "Server listening on " << server_address << std::endl;
  std::cout << "Server config " << config << std::endl;

  std::string local_address = "";
  HINDSIGHT(
    local_address = std::string(hindsight_get_local_address());
    std::cout << "Using " << local_address
              << " for Hindsight breadcrumb" << std::endl;
  )

  // Start the handler threads
  std::cout << "Starting " << nhandlers << " handlers" << std::endl;
  for (int i = 0; i < nhandlers; i++) {
    ServerHandler* handler = new ServerHandler(this, i, cqs[i].get(), local_address, config);
    handlers.push_back(handler);
    threads.push_back(std::thread(&ServerHandler::Run, handler));
  }
}

void ServerImpl::Shutdown() {
  server_->Shutdown();
  alive = false;
  // Always shutdown the completion queue after the server.
  Join();
}

void ServerImpl::Join() {
  for (int i = 0; i < threads.size(); i++) {
    threads[i].join();
  }
}

ChildClient* ServerImpl::GetClient(std::string address) {
  std::lock_guard<std::mutex> guard(clients_mutex);
  auto it = clients.find(address);
  if (it != clients.end()) {
    return it->second;
  }
  ChildClient* client = new ChildClient(address);
  clients[address] = client;
  return client;
}

void ServerHandler::Run() {
  // Spawn a new CallData instance to serve new clients.
  new Request(this, 0);
  void* tag;  // uniquely identifies a request.
  bool ok;
  while (server_->alive) {
    // Block waiting to read the next event from the completion queue. The
    // event is uniquely identified by its tag, which in this case is the
    // memory address of a CallData instance.
    // The return value of Next should always be checked. This return value
    // tells us whether there is any kind of event or cq_ is shutting down.
    GPR_ASSERT(cq_->Next(&tag, &ok));
    reinterpret_cast<Callback*>(tag)->Proceed(ok);
    // static_cast<Callback*>(tag)->Proceed();
  }
  cq_->Shutdown();
}

void ServerHandler::PrepareNextRequest() {
  // The completion queue stuff happens within the request class
  new Request(this, request_id_seed++);
}

// Assumed not to be thread safe
ChildClient* ServerHandler::GetClient(std::string address) {
  auto it = clients.find(address);
  if (it != clients.end()) {
    return it->second;
  }
  ChildClient* client = server_->GetClient(address);
  clients[address] = client;
  return client;
}


Request::Request(ServerHandler* handler, int requestid) : handler_(handler),
    id(requestid), service_(&handler->server_->service_), responder_(&ctx_),
    status_(CREATE), outstanding_children(0) {
  // Invoke the serving logic right away.
  Proceed(true);
}

Request::~Request() {}

void Request::Proceed(bool ok) {
  if (status_ == CREATE) {
    status_ = PROCESS;
    service_->RequestExec(&ctx_, &request_, &responder_, handler_->cq_,
      handler_->cq_, this);

  } else if (status_ == PROCESS) {
    if (!ok) {
      // The completion queue is shutting down 
      // and we don't actually have a request
      delete this;
      return;
    }

    if (request_.debug()) {
      std::cout << "[DEBUG] Received:\n" << request_.DebugString() << "===" << std::endl;
    }

    /* This is the point where an RPC request has just been received */
    HINDSIGHT(  // The HINDSIGHT macro can be done better than this
      if (request_.has_hindsight()) {
        auto hindsight_context = request_.hindsight();

        // First set the trace ID
        hindsight_begin(hindsight_context.trace_id());

        // Then add the provided breadcrumbs
        for (int i = 0; i < hindsight_context.breadcrumb_size(); i++) {
          std::string breadcrumb = hindsight_context.breadcrumb(i);
          hindsight_breadcrumb(breadcrumb.c_str());
        }
      } else {
        std::cout << "no hindsight!" << std::endl;
        hindsight_end();
      }

      HINDSIGHT_LOG("Received new request");
    )

    handler_->PrepareNextRequest();

    API& api_info = handler_->server_->config.get_api(request_.api());

    if (request_.debug()) {
      std::cout << "[DEBUG] Executing API\n" << api_info << "===" << std::endl;
    }

    // Computation can be disabled via the nocompute command line argument
    if (!handler_->server_->nocompute_) {
      MatrixConfig config = handler_->server_->config.get_matrix_config(request_.api());

      if (request_.debug()) {
        std::cout << "[DEBUG] Executing MatrixConfig " << config << std::endl;
      }

      hindsightgrpc::matrix_multiply(config);
    }

    // Use the child-call services based on the API info in the ServiceConfig
    std::vector<Outcall*> child_calls;
    for (auto& child : api_info.children) {
      if (rand() % 100 < child.get_probability()) {
        HINDSIGHT_LOG("Making child call to " + child.get_unique_name());
        child_calls.push_back(&child);
      } else {
        HINDSIGHT_LOG("Not making child call to " + child.get_unique_name());
      }
    }
    if (child_calls.size() > 0) {
      InvokeChildren(child_calls);
    } else {
      Complete();
    }


    if (request_.debug()) {
      std::cout << "[DEBUG] Finished Handling Request" << std::endl;
    }

    // Request still in progress, save its trace state
    HINDSIGHT(
      tracestate = hindsight_detach();
    )
  } else if (status_ == FINISH) {
    HINDSIGHT(
      hindsight_attach(&tracestate);
    )

    if (!ok) {
      // We failed to send the response
      HINDSIGHT_LOG("Unable to send RPC response");
      
      if (request_.debug()) {
        std::cout << "[DEBUG] RPC Response NOT ok\n";
      }

    } else {
      HINDSIGHT_LOG("Rpc response send complete");
    }

    if (request_.debug()) {
      std::cout << "[DEBUG] Request complete\n";
    }

    HINDSIGHT_LOG("Request complete");
    HINDSIGHT(
      hindsight_end();
    )

    // Once in the FINISH state, deallocate ourselves (CallData).
    delete this;

  } else {
    std::cout << "Unexpected transition" << std::endl;
  }
}

void Request::InvokeChildren(std::vector<Outcall*> outcalls) {
  status_ = AWAITCHILDREN;

  for (auto& outcall : outcalls) {
    std::string address = outcall->get_address();
    ChildClient* client = handler_->GetClient(address);
    outstanding_children++;
    client->Call(this, outcall);
  }

  HINDSIGHT_LOG("Awaiting child responses");
}

void Request::ChildResponseReceived(ChildCall* call, bool ok) {
  HINDSIGHT(
    hindsight_attach(&tracestate);
  )

  if (!ok) {
    HINDSIGHT_LOG("Failed to invoke child");

    if (request_.debug()) {
      std::cout << "[DEBUG] Failed to invoke child " << *call->outcall_ << std::endl;
    }
  } else {
    HINDSIGHT_LOG("Child response received");

    if (call->status.ok()) {
      HINDSIGHT_LOG("Received");
      HINDSIGHT_LOG(call->reply.payload());

      if (request_.debug()) {
        std::cout << "[DEBUG] Child response received from " << *call->outcall_ << std::endl;
        std::cout << "[DEBUG] Child response payload: " << call->reply.payload() << std::endl;
      }
    } else {
      HINDSIGHT_LOG("RPC failed");

      if (request_.debug()) {
        std::cout << "[DEBUG] Child RPC failed " << *call->outcall_ << std::endl;
      }
    }
  }

  
  delete call;

  outstanding_children--;
  if (outstanding_children == 0) {
    Complete();
  } else {
    HINDSIGHT_LOG("Awaiting remaining child responses");
  }

  HINDSIGHT(
    tracestate = hindsight_detach();
  )
}

void Request::Complete() {
  HINDSIGHT_LOG("Constructing rpc response");

  // The actual processing.
  std::string prefix("Hello ");
  reply_.set_payload(prefix + request_.api());

  HINDSIGHT(
    reply_.mutable_hindsight()->set_trace_id(hindsight_get_traceid());
    reply_.mutable_hindsight()->add_breadcrumb(handler_->local_address);
  )

  // And we are done! Let the gRPC runtime know we've finished, using the
  // memory address of this instance as the uniquely identifying tag for
  // the event.
  status_ = FINISH;
  responder_.Finish(reply_, Status::OK, this);

  HINDSIGHT_LOG("Sending rpc response");
}

ChildClient::ChildClient(std::string address) : address(address),
  channel(grpc::CreateChannel(address, grpc::InsecureChannelCredentials())),
  stub(HindsightGRPC::NewStub(channel)) {}

ChildClient::~ChildClient() {}

ChildCall* ChildClient::Call(Request* parent, Outcall* outcall) {
  //TODO: Modify this to accept an Outcall parameter
  ChildCall* call = new ChildCall(this, parent, outcall);
  call->SendCall();
  return call;
}

ChildCall::ChildCall(ChildClient* child, Request* parent, Outcall* outcall) : child_(child),
  parent_(parent), outcall_(outcall) {}

ChildCall::~ChildCall() {}

void ChildCall::SendCall() {
  HINDSIGHT_LOG("Sending child rpc call");

  if (parent_->request_.debug()) {
    std::cout << "[DEBUG] Making Child RPC call to " << outcall_ << " " << *outcall_ << std::endl;
  }

  // Create the RPC request
  ExecRequest request;
  request.set_api(outcall_->get_api_name());
  request.set_payload("payload");
  request.set_debug(parent_->request_.debug());
  HINDSIGHT(
    request.mutable_hindsight()->set_trace_id(hindsight_get_traceid());
    request.mutable_hindsight()->add_breadcrumb(
        parent_->handler_->local_address);
  )

  // Start the call using the parent request's completion queue
  response_reader = child_->stub->PrepareAsyncExec(&context, request,
    parent_->handler_->cq_);
  response_reader->StartCall();

  // Register this object's Proceed method as the callback upon completion
  response_reader->Finish(&reply, &status, this);
}

// The callback invoked by gRPC when a response is received
void ChildCall::Proceed(bool ok)  {
  parent_->ChildResponseReceived(this, ok);
}

}  // namespace hindsightgrpc
