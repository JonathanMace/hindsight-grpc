#ifndef _HINDSIGHT_GRPC_CALLBACK_H_
#define _HINDSIGHT_GRPC_CALLBACK_H_

namespace hindsightgrpc {

/* gRPC's completion queue uses void* pointers for any events.
We'll assume that all of these void* pointers are instances of this
Callback class.  We'll call the Proceed function */
class Callback {
  public:
    virtual void Proceed() = 0;
    virtual ~Callback(){};
};

}

#endif