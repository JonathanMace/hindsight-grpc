# hindsight-grpc

## Pre-requisites

### gRPC

Install gRPC, following the gRPC c++ quickstart instructions [here](https://grpc.io/docs/languages/cpp/quickstart/).

At the time of writing, the instructions used gRPC v1.43.0

During gRPC installation, you should follow the instructions for installing gRPC to a local cmake install directory.  In the instructions they refer to this as `$MY_INSTALL_DIR`.  Remember this (or set it in your bashrc) because we will use it when building this project:

* Later on, if we want to install a package, we would add the cmake flag `-DCMAKE_INSTALL_PREFIX=$MY_INSTALL_DIR` to instruct cmake to install to the local directory
* Later on, when building this project, we will be setting the cmake flag `-DCMAKE_PREFIX_PATH=$MY_INSTALL_DIR` to instruct cmake to pull the grpc dependencies from this local directory.

***Note:*** when I followed the default instructions on an MPI machine, everything worked *except* for installing zlib, which for some reason was ignoring the local directory installation flag.  If you encounter this problem it can be rectified by adding `-DgRPC_ZLIB_PROVIDER=package` to your cmake command, before building and installing.

### Hindsight

Follow the instructions to build and install Hindsight https://gitlab.mpi-sws.org/cld/tracing/hindsight

Unlike gRPC, Hindsight must be installed system-wide using sudo.

## Building this project

```
mkdir build
cd build
cmake -DCMAKE_PREFIX_PATH=$MY_INSTALL_DIR ..
make
```

This should produce some binaries in the `build` directory

## Running

### Running a Server

After building, you can run a standalone server using the following command:

```
./server standalone
```

To enable hindsight, run

```
./server --hindsight standalone
```

To run a server from a more complicated topology, you must specify a topology and addresses file, as well as a matching service_name that is defined in those files.

```
./server -t /path/to/topology.json -a /path/to/addresses.json [--hindsight] service_name
```
This will run the server.

For example, the full command for the standalone server can alternately be specified as:
```
./server -t ../config/single_server_topology.json -a ../config/single_server_addresses.json --hindsight service1
```

#### Server Command-Line Arguments

Run `./server --help` for a full description of server arguments:

```
Usage: server [OPTION...] SERV
A gRPC-based benchmarking program for building a topology of RPC servers that
connect to each other.  Addresses and topologies are provided via a config file
-- see the config directory for examples.
To run a standalone server, run ./server standalone -- otherwise, SERV must be
specified along with an addresses and topology file, and SERV must be defined
in the topology file and match the serv argument given to the hindsigt agent.

  -a, --addresses=FILE       An addresses file.  This is required.  See
                             config/example_addresses.json for an example.
  -c, --concurrency=NUM      The server concurrency, ie the number of request
                             processing threads to run
  -h, --hindsight            Enable hindsight tracing
  -t, --topology=FILE        A topology file.  This is required.  See
                             config/example_topology.json for an example.
  -?, --help                 Give this help list
      --usage                Give a short usage message

Mandatory or optional arguments to long options are also mandatory or optional
for any corresponding short options.
```

### Running a Client

To run a client to the standalone server, use the following command:

```
./client standalone
```

The client continuously submits requests and prints its throughput to the command line once per second.

As with the server, you can run a client to a more complicated topology by specifying a topology and addresses file

```
./client -t /path/to/topology.json -a /path/to/addresses.json service_name
```

For example, the full command for the standalone client can alternately be specified as:
```
./client -t ../config/single_server_topology.json -a ../config/single_server_addresses.json service1
```

#### Client Command-Line Arguments

Run `./client --help` for a full description of client arguments:

```
Usage: client [OPTION...] SERV
A gRPC async client to the server.  The SERV argument specifies which server
from the topology file to connect to.To run a standalone client, simply run
./server standalone

  -a, --addresses=FILE       An addresses file.  This is required.  See
                             config/example_addresses.json for an example.
  -c, --concurrency=NUM      The number of concurrent client threads to run.
                             Each thread has its own RPC client.  Default 10.
  -r, --requests             The number of concurrent outstanding requests per
                             client.  Default 10.
  -t, --topology=FILE        A topology file.  This is required.  See
                             config/example_topology.json for an example.
  -?, --help                 Give this help list
      --usage                Give a short usage message

Mandatory or optional arguments to long options are also mandatory or optional
for any corresponding short options.
```

#### Running multiple servers

To run a slightly more complicated topology, you can run the following on the same machine

```
./server --t ../config/example_topology.json  -a ../config/example_addresses.json service1
./server --t ../config/example_topology.json  -a ../config/example_addresses.json service2
./server --t ../config/example_topology.json  -a ../config/example_addresses.json service3
``` 

Then run a client:

```
./client --t ../config/example_topology.json  -a ../config/example_addresses.json service1
```


### Adjusting work per request

Currently the RPC server does some calculations for each RPC request:

[src/hindsightgrpc/server.cc#L183-190](https://gitlab.mpi-sws.org/cld/tracing/hindsight-grpc/-/blob/main/src/hindsightgrpc/server.cc#L183-190)

```
float* values = new float[10000];
float x = 5.0;
for (int i = 0; i < 100000; i++) {
  values[i * 9999 % 10000] = (x *= 1.156);
}
```

This is just an arbitrary computation.  Remove it to make RPCs really fast.

### Making child calls

We have currently implemented the ability to make child calls to other RPC servers, but this is not currently utilized.  Some placeholder code exists where this could be updated:

[src/hindsightgrpc/server.cc#L195-209](https://gitlab.mpi-sws.org/cld/tracing/hindsight-grpc/-/blob/main/src/hindsightgrpc/server.cc#L195-209)
In the above location (which is currently disabled because the if condition always evaluates to false), it would invoke some children.  This will change in future when the server is more configurable (e.g. using the Alibaba trace statistics).
