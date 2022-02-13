#include "request.h"

#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <cstdlib>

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
using helloworld::Greeter;
using helloworld::HelloReply;
using helloworld::HelloRequest;

void Request::Proceed() {
  if (status_ == CREATE) {
    std::cout << "create " << id << std::endl;
    // Make this instance progress to the PROCESS state.
    status_ = PROCESS;

    // As part of the initial CREATE state, we *request* that the system
    // start processing SayHello requests. In this request, "this" acts are
    // the tag uniquely identifying the request (so that different CallData
    // instances can serve different requests concurrently), in this case
    // the memory address of this CallData instance.
    service_->RequestSayHello(&ctx_, &request_, &responder_, cq_, cq_,
                              this);
  } else if (status_ == PROCESS) {
    // Spawn a new CallData instance to serve new clients while we process
    // the one for this CallData. The instance will deallocate itself as
    // part of its FINISH state.
    new Request(service_, child, cq_, id+1);
    std::cout << "process " << id << std::endl;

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
    outstanding_children++;
    new ChildCall(child, this);
  }
}

void Request::ChildResponseReceived() {
  outstanding_children--;
  if (outstanding_children == 0) {
    Complete();
  }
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

void ChildCall::SendCall(std::shared_ptr<Channel> channel) {
  std::unique_ptr<Greeter::Stub> stub = Greeter::NewStub(channel);

  std::cout << "create child call " << std::endl;
  // Make this instance progress to the RECEIVE state.
  status_ = RECEIVE;


  // Data we are sending to the server.
  HelloRequest request;
  request.set_name("BLAH");

  // stub_->PrepareAsyncSayHello() creates an RPC object, returning
  // an instance to store in "call" but does not actually start the RPC
  // Because we are using the asynchronous API, we need to hold on to
  // the "call" instance in order to get updates on the ongoing RPC.
  response_reader =
      stub->PrepareAsyncSayHello(&context, request, parent_->cq_);

  // StartCall initiates the RPC call
  response_reader->StartCall();

  // Request that, upon completion of the RPC, "reply" be updated with the
  // server's response; "status" with the indication of whether the operation
  // was successful. Tag the request with the memory address of the call
  // object.
  response_reader->Finish(&reply, &status, this);
}

// Proceed is called when a response is received
void ChildCall::Proceed() {
  if (status.ok())
    std::cout << "Greeter received: " << reply.message() << std::endl;
  else
    std::cout << "RPC failed" << std::endl;
  
  parent_->ChildResponseReceived();

  delete this;
}