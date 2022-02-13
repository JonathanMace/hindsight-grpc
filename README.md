# hindsight-grpc

### Pre-requisites

Install gRPC, following the gRPC c++ quickstart instructions [here](https://grpc.io/docs/languages/cpp/quickstart/).

At the time of writing, the instructions used gRPC v1.43.0

During gRPC installation, you should follow the instructions for installing gRPC to a local cmake install directory.  In the instructions they refer to this as `$MY_INSTALL_DIR`.  Remember this (or set it in your bashrc) because we will use it when building this project:

* Later on, if we want to install a package, we would add the cmake flag `-DCMAKE_INSTALL_PREFIX=$MY_INSTALL_DIR` to instruct cmake to install to the local directory
* Later on, when building this project, we will be setting the cmake flag `-DCMAKE_PREFIX_PATH=$MY_INSTALL_DIR` to instruct cmake to pull the grpc dependencies from this local directory.

***Note:*** when I followed the default instructions on an MPI machine, everything worked *except* for installing zlib, which for some reason was ignoring the local directory installation flag.  If you encounter this problem it can be rectified by adding `-DgRPC_ZLIB_PROVIDER=package` to your cmake command, before building and installing.

### Building this project

```
mkdir build
cd build
cmake -DCMAKE_PREFIX_PATH=$MY_INSTALL_DIR ..
make
```

This should produce some binaries in the `build` directory