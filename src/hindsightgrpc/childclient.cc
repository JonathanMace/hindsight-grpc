#include "childclient.h"

namespace hindsightgrpc {

ChildClient::ChildClient(std::string address) : address(address), 
  channel(grpc::CreateChannel(address, grpc::InsecureChannelCredentials())),
  stub(Greeter::NewStub(channel)) {}

ChildClient::~ChildClient() {}

ChildCall* ChildClient::Call(Request* parent) {
  ChildCall* call = new ChildCall(this, parent);
  call->SendCall();
  return call;
}

ChildClient::ChildCall(ChildClient* child, Request* parent) : child_(child), parent_(parent) {}
ChildClient::~ChildCall(){}

void ChildClient::SendCall() {
  std::cout << "create child call " << std::endl;

  // Create the RPC request
  HelloRequest request;
  request.set_name("BLAH");

  // Start the call using the parent request's completion queue
  response_reader = stub->PrepareAsyncSayHello(&context, request, parent_->cq_);
  response_reader->StartCall();

  // Register this object's Proceed method as the callback upon completion
  response_reader->Finish(&reply, &status, this);
}

// The callback invoked by gRPC when a response is received
void ChildClient::Proceed()  {
  parent_->ChildResponseReceived(this);
}

}