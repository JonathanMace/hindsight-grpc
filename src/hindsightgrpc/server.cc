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
#include "../tracing/grpc_propagation.h"

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>
#include <json.hpp>

#include "opentelemetry/trace/scope.h"
#include "opentelemetry/trace/span_startoptions.h"
#include "opentelemetry/trace/context.h"
#include "opentelemetry/context/runtime_context.h"
#include "opentelemetry/trace/span_metadata.h"

extern "C" {
  #include "hindsight.h"
  #include "common.h"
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
using opentelemetry::trace::Scope;
using json = nlohmann::json;

// Hindsight is enabled or disabled based on command-line arguments
bool hindsight_enabled = false;
#define HINDSIGHT(x) {if (hindsight_enabled) {x}}

// Opentelemetry is enabled or disabled based on command-line arguments
bool opentelemetry_enabled = false;
#define OPENTELEMETRY(x) {if (opentelemetry_enabled) {x}}

// Request debugging is specified as an RPC argument so this macro is actually always-on
#define REQUESTDEBUG(x) {x}


namespace hindsightgrpc {

// Used by command-line to set hindsight tracing on or off
void set_hindsight_enabled(bool is_enabled) {
  hindsight_enabled = is_enabled;
}

// Used by command-line to set opentelemetry on or off
void set_opentelemetry_enabled(bool is_enabled) {
  opentelemetry_enabled = is_enabled;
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
    /* In direct Hindsight mode, we need to store the local address for use as breadcrumb */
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

    // Debug logging is orthogonal to tracing
    REQUESTDEBUG(
      if (request_.debug()) {
        std::cout << "[DEBUG] Received:\n" << request_.DebugString() << "===" << std::endl;
        std::cout << "[DEBUG] Received context:\n";
        auto &metadata = ctx_.client_metadata();
        for (auto it = metadata.begin(); it != metadata.end(); ++it) {
          std::cout << "  " << (*it).first << ": " << (*it).second << std::endl;
        }
        std::cout << "===" << std::endl;
      }
    )

    std::shared_ptr<Scope> exec_scope;
    OPENTELEMETRY(
      // Extract the trace metadata from the received RPC
      auto defaults = opentelemetry::context::Context{};
      auto received_context = handler_->propagator_->Extract(GrpcServerCarrier(&this->ctx_), defaults);
      auto remote_span = opentelemetry::trace::GetSpan(received_context);

      // Create the end-to-end request span using the received trace metadata
      opentelemetry::trace::StartSpanOptions options;
      options.parent = remote_span->GetContext();
      request_span = handler_->tracer_->StartSpan("HindsightGRPC/Exec", options);
      request_span->SetAttribute("API", request_.api());

      // span_ will be the active span until exec_scope is destroyed
      exec_scope = std::make_shared<Scope>(request_span);
    )

    std::shared_ptr<Scope> process_scope;
    nostd::shared_ptr<Span> span;
    OPENTELEMETRY(
      // Create a nested span for PROCESS specifically
      span = handler_->tracer_->StartSpan("HindsightGRPC/Exec/Process");
      process_scope = std::make_shared<Scope>(span);
    )

    HINDSIGHT(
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

      hindsight_log("Received new request");
    )

    handler_->PrepareNextRequest();

    API& api_info = handler_->server_->config.get_api(request_.api());

    REQUESTDEBUG(
      if (request_.debug()) {
        std::cout << "[DEBUG] Executing API\n" << api_info << "===" << std::endl;
      }
    )
    OPENTELEMETRY(
      span->AddEvent("Executing API");
      span->SetAttribute("Exec", api_info.get_exec());
    )
    HINDSIGHT(
      hindsight_log("Executing API");
    )

    // Computation can be disabled via the nocompute command line argument
    uint64_t exec_duration = 0;
    if (!handler_->server_->nocompute_) {
      MatrixConfig config = handler_->server_->config.get_matrix_config(request_.api());

      REQUESTDEBUG(
        if (request_.debug()) {
          std::cout << "[DEBUG] Executing MatrixConfig " << config << std::endl;
        }
      )

      uint64_t begin = nanos();
      double result = hindsightgrpc::matrix_multiply(config);
      exec_duration = nanos() - begin;

      REQUESTDEBUG(
        if (request_.debug()) {
          std::cout << "[DEBUG] Took " << exec_duration << " nanos to calculate " << result << std::endl;
        }
      )
    }

    OPENTELEMETRY(
      span->SetAttribute("MatrixExec", exec_duration);
    )


    OPENTELEMETRY(
      span->AddEvent("Calling Children");
    )

    // Use the child-call services based on the API info in the ServiceConfig
    std::vector<Outcall*> child_calls;
    for (auto& child : api_info.children) {
      if (rand() % 100 < child.get_probability()) {
        child_calls.push_back(&child);
      } else {
        OPENTELEMETRY(
          span->AddEvent("Not making child call to " + child.get_unique_name());
        )
        HINDSIGHT(
          hindsight_log("Not making child call to " + child.get_unique_name());
        )
      }
    }

    if (child_calls.size() > 0) {
      InvokeChildren(child_calls);
      
      OPENTELEMETRY(
        span->AddEvent("Awaiting Child Responses");
      )
    } else {

      OPENTELEMETRY(
        span->AddEvent("Not making child calls");
      )

      Complete();
    }

    REQUESTDEBUG(
      if (request_.debug()) {
        std::cout << "[DEBUG] Finished Handling Request" << std::endl;
      }
    )

    // Request still in progress, save its trace state
    HINDSIGHT(
      tracestate = hindsight_detach();
    )

    OPENTELEMETRY(
      // End the inner span but leave the outer span
      span->End();
    )
  } else if (status_ == FINISH) {
    std::shared_ptr<Scope> scope;
    nostd::shared_ptr<Span> span;
    OPENTELEMETRY(
      span = handler_->tracer_->StartSpan("HindsightGRPC/Exec/Finish");
      scope = std::make_shared<Scope>(span);
    )
    HINDSIGHT(
      hindsight_attach(&tracestate);
    )


    OPENTELEMETRY(
      span->AddEvent("Finishing request");
    )
    HINDSIGHT(
      hindsight_log("Finishing request");
    )

    if (!ok) {
      OPENTELEMETRY(
        span->SetStatus(opentelemetry::trace::StatusCode::kError, "RPC response was not OK");
      )
      HINDSIGHT(
        hindsight_log("RPC response was not OK");
      )
      REQUESTDEBUG(
        if (request_.debug()) {
          std::cout << "[DEBUG] RPC Response NOT ok\n";
        }
      )
    } else {
      OPENTELEMETRY(
        span->SetStatus(opentelemetry::trace::StatusCode::kOk, "RPC Response was OK");
      )
      HINDSIGHT(
        hindsight_log("RPC Response was OK");
      )
      REQUESTDEBUG(
        if (request_.debug()) {
          std::cout << "[DEBUG] Request complete\n";
        }
      )
    }

    OPENTELEMETRY(
      span->AddEvent("Request complete");
    )
    HINDSIGHT(
      hindsight_log("Request complete");
    )

    OPENTELEMETRY(
      span->End();
    )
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

  // HINDSIGHT_LOG("Awaiting child responses");
}

void Request::ChildResponseReceived(ChildCall* call, bool ok) {
  HINDSIGHT(
    hindsight_attach(&tracestate);
  )

  if (!ok) {
    HINDSIGHT(
      hindsight_log("Failed to invoke child");
    )
    OPENTELEMETRY(
      call->childcall_span->AddEvent("Failed to invoke child");
    )
    REQUESTDEBUG(
      if (request_.debug()) {
        std::cout << "[DEBUG] Failed to invoke child " << *call->outcall_ << std::endl;
      }
    )
  } else {
    HINDSIGHT(
      hindsight_log("Child response received");
    )
    OPENTELEMETRY(
      call->childcall_span->AddEvent("Child response received");
    )

    if (call->status.ok()) {
      HINDSIGHT(
        hindsight_log("Child response was OK");
        hindsight_log(call->reply.payload());
      )
      OPENTELEMETRY(
        call->childcall_span->SetAttribute("Response payload", call->reply.payload());
        call->childcall_span->SetStatus(opentelemetry::trace::StatusCode::kOk, "Child response was OK");
      )
      REQUESTDEBUG(
        if (request_.debug()) {
          std::cout << "[DEBUG] Child response received from " << *call->outcall_ << std::endl;
          std::cout << "[DEBUG] Child response payload: " << call->reply.payload() << std::endl;
        }
      )

    } else {
      HINDSIGHT(
        hindsight_log("Child response was not OK");
      )
      OPENTELEMETRY(
        call->childcall_span->SetStatus(opentelemetry::trace::StatusCode::kError, "Child response was not OK");
      )
      REQUESTDEBUG(
        if (request_.debug()) {
          std::cout << "[DEBUG] Child RPC failed " << *call->outcall_ << std::endl;
        }
      )
    }
  }

  
  delete call;

  outstanding_children--;
  if (outstanding_children == 0) {
    Complete();
  }

  HINDSIGHT(
    tracestate = hindsight_detach();
  )
}

void Request::Complete() { 
  nostd::shared_ptr<Span> span;
  std::shared_ptr<Scope> scope;
  OPENTELEMETRY(
    span = handler_->tracer_->StartSpan("HindsightGRPC/Exec/Complete");
    scope = std::make_shared<Scope>(span);
  )

  std::string prefix("Hello ");
  reply_.set_payload(prefix + request_.api());

  HINDSIGHT(
    reply_.mutable_hindsight()->set_trace_id(hindsight_get_traceid());
    reply_.mutable_hindsight()->add_breadcrumb(handler_->local_address);
  )

  status_ = FINISH;
  responder_.Finish(reply_, Status::OK, this);

  HINDSIGHT(
    hindsight_log("Sending RPC response");
  )
  OPENTELEMETRY(
    span->AddEvent("Sending RPC response");
    span->End();
  )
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
  parent_(parent), outcall_(outcall) {
  this->childcall_span = parent_->handler_->tracer_->StartSpan("HindsightGRPC/ChildCall");
}

ChildCall::~ChildCall() {}

void ChildCall::SendCall() {
  std::shared_ptr<Scope> childcall_scope;
  std::shared_ptr<Scope> scope;
  nostd::shared_ptr<Span> span;
  OPENTELEMETRY(
    childcall_scope = std::make_shared<Scope>(childcall_span);

    childcall_span->AddEvent("Making child RPC call");

    span = parent_->handler_->tracer_->StartSpan("HindsightGRPC/ChildCall/Prepare");
    span->SetAttribute("Destination", outcall_->get_unique_name());
    span->SetAttribute("Breadcrumb", outcall_->get_breadcrumb());
    span->SetAttribute("API", outcall_->get_api_name());

    scope = std::make_shared<Scope>(span);
  )

  HINDSIGHT(
    hindsight_log("Making child RPC call");
  )

  REQUESTDEBUG(
    if (parent_->request_.debug()) {
      std::cout << "[DEBUG] Making Child RPC call to " << outcall_ << " " << *outcall_ << std::endl;
    }
  )

  // Create the RPC request
  ExecRequest request;
  request.set_api(outcall_->get_api_name());
  request.set_payload("payload");

  /* Context propagation */
  REQUESTDEBUG(
    request.set_debug(parent_->request_.debug());
  )
  HINDSIGHT(
    request.mutable_hindsight()->set_trace_id(hindsight_get_traceid());
    request.mutable_hindsight()->add_breadcrumb(
        parent_->handler_->local_address);
  )
  OPENTELEMETRY(
    // Inject the OT context into the gRPC context
    auto current_ctx = opentelemetry::context::RuntimeContext::GetCurrent();
    GrpcClientCarrier carrier(&context);
    parent_->handler_->propagator_->Inject(carrier, current_ctx);
  )

  // Start the call using the parent request's completion queue
  response_reader = child_->stub->PrepareAsyncExec(&context, request,
    parent_->handler_->cq_);
  response_reader->StartCall();

  // Register this object's Proceed method as the callback upon completion
  response_reader->Finish(&reply, &status, this);

  OPENTELEMETRY(
    span->AddEvent("Child RPC call initiated");
  )
  HINDSIGHT(
    hindsight_log("Child RPC call initiated");
  )
}

// The callback invoked by gRPC when a response is received
void ChildCall::Proceed(bool ok)  {
  parent_->ChildResponseReceived(this, ok);
}

}  // namespace hindsightgrpc
