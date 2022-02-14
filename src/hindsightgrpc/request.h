#ifndef _HINDSIGHT_GRPC_REQUEST_H_
#define _HINDSIGHT_GRPC_REQUEST_H_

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

#include "callback.h"
#include "childclient.h"
#include "server.h"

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

class ServerHandler;

class Request : public Callback {
  public:
    Request(ServerHandler* handler, int requestid);
    ~Request();

    void Proceed();
    void InvokeChildren(int nchildren);
    void ChildResponseReceived(ChildCall* call);
    void Complete();

   public:
    int id;
    ServerHandler* handler_;
    Greeter::AsyncService* service_;

    // gRPC request and response
    HelloRequest request_;
    HelloReply reply_;

    // gRPC pieces about the request
    ServerContext ctx_;
    ServerAsyncResponseWriter<HelloReply> responder_;

    // Implemented as a state machine similar to the gRPC async example
    enum CallStatus { CREATE, PROCESS, AWAITCHILDREN, FINISH };
    CallStatus status_;

    int outstanding_children;
};

}


#endif // _HINDSIGHT_GRPC_REQUEST_H_