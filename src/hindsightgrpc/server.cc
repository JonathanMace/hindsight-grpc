#include "server.h"

#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <atomic>

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>

extern "C" {
	#include "hindsight.h"
}

#include "helloworld.grpc.pb.h"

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
using helloworld::Greeter;
using helloworld::HelloReply;
using helloworld::HelloRequest;

namespace hindsightgrpc {

ServerImpl::ServerImpl() : alive(true), clients() {}

ServerImpl::~ServerImpl() {
  Shutdown();
}

void ServerImpl::Run(int nhandlers) {
  std::string server_address("0.0.0.0:50051");

  // Build the gRPC server
  ServerBuilder builder;
  builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
  builder.RegisterService(&service_);
  for (int i = 0; i < nhandlers; i++) {
    cqs.push_back(builder.AddCompletionQueue());
  }
  server_ = builder.BuildAndStart();
  std::cout << "Server listening on " << server_address << std::endl;

  // Start the handler threads
  for (int i = 0; i < nhandlers; i++) {
    ServerHandler* handler = new ServerHandler(this, i, cqs[i].get());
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
  std::cout << "Handler " << handlerid_ << " running" << std::endl;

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
    GPR_ASSERT(ok);
    ((Callback*) tag)->Proceed();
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


Request::Request(ServerHandler* handler, int requestid) : handler_(handler), id(requestid), 
    service_(&handler->server_->service_), responder_(&ctx_), status_(CREATE), outstanding_children(0) {
  // Invoke the serving logic right away.
  Proceed();
}

Request::~Request(){}

void Request::Proceed() {
  if (status_ == CREATE) {
    std::cout << "create " << id << std::endl;
    status_ = PROCESS;
    service_->RequestSayHello(&ctx_, &request_, &responder_, handler_->cq_, handler_->cq_, this);

  } else if (status_ == PROCESS) {
    std::cout << "process " << id << std::endl;
    handler_->PrepareNextRequest();

    // Make some number of child calls
    if (rand() % 2 == 0) {
      // make child responses
      InvokeChildren(1);
    } else {
      std::cout << "Not invoking children" << std::endl;
      Complete();
    }

  } else if (status_ == FINISH) {
    std::cout << "finish " << id << std::endl;
    GPR_ASSERT(status_ == FINISH);
    // Once in the FINISH state, deallocate ourselves (CallData).
    delete this;

  } else {
    std::cout << "UHOH" << std::endl;
  }
}

void Request::InvokeChildren(int nchildren) {
  status_ = AWAITCHILDREN;

  std::cout << "Invoking " << nchildren << " children" << std::endl;


  for (int i = 0; i < nchildren; i++) {
    ChildClient* client = handler_->GetClient("127.0.0.1:50051");
    outstanding_children++;
    client->Call(this);
  }
}

void Request::ChildResponseReceived(ChildCall* call) {
  if (call->status.ok()) {
    std::cout << "Greeter received: " << call->reply.message() << std::endl;
  } else {
    std::cout << "RPC failed" << std::endl;
  }
  delete call;
}

void Request::Complete() {
  // The actual processing.
  std::string prefix("Hello ");
  reply_.set_message(prefix + request_.name());

  // And we are done! Let the gRPC runtime know we've finished, using the
  // memory address of this instance as the uniquely identifying tag for
  // the event.
  status_ = FINISH;
  responder_.Finish(reply_, Status::OK, this);
}

ChildClient::ChildClient(std::string address) : address(address), 
  channel(grpc::CreateChannel(address, grpc::InsecureChannelCredentials())),
  stub(Greeter::NewStub(channel)) {}

ChildClient::~ChildClient() {}

ChildCall* ChildClient::Call(Request* parent) {
  ChildCall* call = new ChildCall(this, parent);
  call->SendCall();
  return call;
}

ChildCall::ChildCall(ChildClient* child, Request* parent) : child_(child), parent_(parent) {}

ChildCall::~ChildCall(){}

void ChildCall::SendCall() {
  std::cout << "create child call " << std::endl;

  // Create the RPC request
  HelloRequest request;
  request.set_name("BLAH");

  // Start the call using the parent request's completion queue
  response_reader = child_->stub->PrepareAsyncSayHello(&context, request, parent_->handler_->cq_);
  response_reader->StartCall();

  // Register this object's Proceed method as the callback upon completion
  response_reader->Finish(&reply, &status, this);
}

// The callback invoked by gRPC when a response is received
void ChildCall::Proceed()  {
  parent_->ChildResponseReceived(this);
}

}