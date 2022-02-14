#ifndef _HINDSIGHT_GRPC_CHILDCLIENT_H_
#define _HINDSIGHT_GRPC_CHILDCLIENT_H_

#include "callback.h"
#include "request.h"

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

class ChildClient;
class Request;

class ChildCall : public Callback {
  public:
    ChildCall(ChildClient* child, Request* parent);
    ~ChildCall();

    // Initiates the call
    void SendCall();

    // The callback invoked by gRPC when a response is received
    void Proceed();

  private:
    // Server pieces
    ChildClient* child_;
    Request* parent_;
    
    // gRPC pieces
    ClientContext context;
    std::unique_ptr<ClientAsyncResponseReader<HelloReply>> response_reader;

  public:
    // gRPC reply
    Status status;
    HelloReply reply;

};

/* A client to another gRPC server */
class ChildClient {
  public:
    ChildClient(std::string address);
    ~ChildClient();

    ChildCall* Call(Request* parent);

  private:
    std::string address;
    std::shared_ptr<Channel> channel;
    std::unique_ptr<Greeter::Stub> stub;
};

}
#endif // _HINDSIGHT_GRPC_CHILDCLIENT_H_