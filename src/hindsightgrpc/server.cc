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
#include "request.h"

using grpc::Server;
using grpc::ServerAsyncResponseWriter;
using grpc::ServerBuilder;
using grpc::ServerCompletionQueue;
using grpc::ServerContext;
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



}