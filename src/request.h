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
using helloworld::Greeter;
using helloworld::HelloReply;
using helloworld::HelloRequest;

class Callback {
  public:
    virtual void Proceed() = 0;
    virtual ~Callback(){};
};

class Request : public Callback {
  public:
    Request(Greeter::AsyncService* service, std::shared_ptr<Channel> child, ServerCompletionQueue* cq, int id)
        : service_(service), cq_(cq), responder_(&ctx_), status_(CREATE), id(id), outstanding_children(0),
        child(child) {
      // Invoke the serving logic right away.
      Proceed();
    }
    ~Request(){};


    void Proceed();
    void InvokeChildren(int nchildren);
    void ChildResponseReceived();
    void Complete();

   public:
    // The means of communication with the gRPC runtime for an asynchronous
    // server.
    Greeter::AsyncService* service_;
    // The producer-consumer queue where for asynchronous server notifications.
    ServerCompletionQueue* cq_;
    // Context for the rpc, allowing to tweak aspects of it such as the use
    // of compression, authentication, as well as to send metadata back to the
    // client.
    ServerContext ctx_;

    // What we get from the client.
    HelloRequest request_;
    // What we send back to the client.
    HelloReply reply_;

    // The means to get back to the client.
    ServerAsyncResponseWriter<HelloReply> responder_;

    std::shared_ptr<Channel> child;

    // Let's implement a tiny state machine with the following states.
    enum CallStatus { CREATE, PROCESS, AWAITCHILDREN, FINISH };
    CallStatus status_;  // The current serving state.
    int id;

    int outstanding_children;
};

class ChildCall : public Callback {
  public:
    ChildCall(std::shared_ptr<Channel> child, Request* parent) : parent_(parent) {
      // Make the child call immediately
      SendCall(child);
    }
    ~ChildCall(){};

    void SendCall(std::shared_ptr<Channel> child);
    void Proceed();

  private:
    // Container for the data we expect from the server.
    HelloReply reply;

    // Context for the client. It could be used to convey extra information to
    // the server and/or tweak certain RPC behaviors.
    ClientContext context;

    // Storage for the status of the RPC upon completion.
    Status status;

    Request* parent_;

    std::unique_ptr<ClientAsyncResponseReader<HelloReply>> response_reader;

    // Let's implement a tiny state machine with the following states.
    enum CallStatus { SEND, RECEIVE };
    CallStatus status_;  // The current serving state.

};


#endif // _HINDSIGHT_GRPC_REQUEST_H_