/*
 *
 * Copyright 2015 gRPC authors.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 */

#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <atomic>

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>
#include "helloworld.h"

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


class ServerImpl final {
 public:
  ServerImpl() : alive(true) {}
  ~ServerImpl() {
    Shutdown();
  }

  // There is no shutdown handling in this code.
  void Run(int nthreads) {
    std::string server_address("0.0.0.0:50051");

    ServerBuilder builder;
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
    builder.RegisterService(&service_);

    for (int i = 0; i < nthreads; i++) {
      cqs.push_back(builder.AddCompletionQueue());
    }
    // Finally assemble the server.
    server_ = builder.BuildAndStart();
    std::cout << "Server listening on " << server_address << std::endl;

    // Proceed to the server's main loop.
    for (int i = 0; i < nthreads; i++) {
      threads.push_back(std::thread(&ServerImpl::RunHandler, this, i));
    }
  }

  void Shutdown() {
    server_->Shutdown();
    alive = false;
    // Always shutdown the completion queue after the server.
    Join();
  }

  void Join() {
    for (int i = 0; i < threads.size(); i++) {
      threads[i].join();
    }
  }

 private:
  // This can be run in multiple threads if needed.
  void RunHandler(int handlerid) {
    std::cout << "Handler " << handlerid << " running" << std::endl;
    
    std::shared_ptr<Channel> channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());

    ServerCompletionQueue* cq = cqs[handlerid].get();

    // Spawn a new CallData instance to serve new clients.
    new Request(&service_, channel, cq, 0);
    void* tag;  // uniquely identifies a request.
    bool ok;
    while (alive) {
      // Block waiting to read the next event from the completion queue. The
      // event is uniquely identified by its tag, which in this case is the
      // memory address of a CallData instance.
      // The return value of Next should always be checked. This return value
      // tells us whether there is any kind of event or cq_ is shutting down.
      GPR_ASSERT(cq->Next(&tag, &ok));
      GPR_ASSERT(ok);
      ((Callback*) tag)->Proceed();
      // static_cast<Callback*>(tag)->Proceed();
    }
    cq->Shutdown();
  }

  Greeter::AsyncService service_;
  std::unique_ptr<Server> server_;
  std::vector<std::unique_ptr<ServerCompletionQueue>> cqs;
  std::vector<std::thread> threads;
  std::atomic_bool alive;
};

int main(int argc, char** argv) {
  hindsight_init("hello_world");
  ServerImpl server;
  server.Run(1);
  server.Join();

  return 0;
}
