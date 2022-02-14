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

#include "childclient.h"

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
    ChildClient* client = handler_->server_->GetClient("127.0.0.1:50051");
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


}