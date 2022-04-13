import json
import time
import subprocess
import signal
import argparse
import time
import numpy as np
import math
import os
import pandas as pd

parser = argparse.ArgumentParser(description='Run hindsight-grpc in multiple different configurations to measure application-level overhead.  Experiments in papers use the default arguments')
parser.add_argument("out", metavar="DIR", type=str, help="Output directory for process logs and results")
parser.add_argument("--benchmark", metavar="BENCHMARK", type=str, default="two", help="Name of the benchmark to run.  Currently supported benchmarks: one two four.  Default two")
parser.add_argument("--hindsight", metavar="PATH", type=str, default="~/hindsight", help='Path to hindsight directory. Default ~/hindsight')
parser.add_argument("--ot_collector", metavar="PATH", type=str, default="~/otel46/otelcontribcol_linux_amd64", help='Path to opentelemetry collector binary.  Default ~/otel46/otelcontribcol_linux_amd64')
parser.add_argument("--server_concurrency", metavar="NUM", type=int, default=8, help='Value to use for server --concurrency parameter.  Default 8.')
parser.add_argument("--nocompute", action='store_true', help='Set servers to -nocompute mode.  Default false')
parser.add_argument("--verbose", action='store_true', help='Print more info about experiments')
parser.add_argument("--tracing", metavar="TRACER", type=str, default="none,hindsight,ot-jaeger", help='Tracers to use as comma-separated list.  Default none,hindsight,ot-jaeger')
parser.add_argument("--openloop", metavar="NUM", type=str, default="32,128,320,1280", help='Integers as a comma-separated list.  Will run open-loop experiments for each integer specified as the request rate.  Default 32,128,320,1280.  Rates are per-client')
parser.add_argument("--closedloop", metavar="NUM", type=str, default="4", help='Integers as a comma-separated list.  Will run closed-loop experiments for each integer specified as the concurrency.  Default 4.  Rates are per-client')
parser.add_argument("--clients", metavar="NUM", type=str, default="32", help='Number of clients to run. Default 32.')
parser.add_argument('-s', "--sampling", metavar="NUM", type=str, default="0,0.01,0.1,1", help='Sampling / trigger percentage to use.  With opentelemetry this sets head-sampling probability.  With hindsight this sets trigger percentage.  Comma-separated string of floats.  Default 0,0.01,0.1,1')
parser.add_argument('-d', "--duration", metavar="NUM", type=int, default=10, help='Benchmark duration')

def make_cmd(args, outdir, tmpdir, tracing, requests, sampling, openloop):
  cmd_args = ["python3", "run_benchmark.py"]
  cmd_args += ["--benchmark", args.benchmark]
  cmd_args += ["--server_concurrency", args.server_concurrency]
  if args.nocompute:
    cmd_args += ["--nocompute"]
  cmd_args += ["--tracing", tracing]
  if tracing == "hindsight" or tracing == "ot-hindsight":
    cmd_args += ["--hindsight", args.hindsight]
  elif tracing.startswith("ot-"):
    cmd_args += ["--ot_collector", args.ot_collector]
  if openloop:
    cmd_args += ["--openloop"]
  cmd_args += ["-r", requests]
  cmd_args += ["-c", args.clients]
  cmd_args += ["-s", sampling]
  cmd_args += ["--silent"]
  cmd_args += ["-d", args.duration]
  cmd_args += ["--tmp", tmpdir]
  cmd_args += [outdir]

  cmd = [str(v) for v in cmd_args]
  if args.verbose:
    print(" ".join(cmd))
  return cmd

def make_cmds(args):
  openloops = [r for r in args.openloop.split(",") if r != ""]
  closedloops = [c for c in args.closedloop.split(",") if c != ""]
  tracers = [t for t in args.tracing.split(",") if t != ""]
  samplerates = [r for r in args.sampling.split(",") if r != ""]

  base_outdir = "%s/out" % args.out
  base_tmpdir = "%s/tmp" % args.out

  cmds = []

  # Do openloops first
  for requests in openloops:
    rate = int(requests) * int(args.clients)
    for tracer in tracers:
      if tracer == "none":
        experiment_name = "openloop-%d-notracing" % (rate, )
        outdir = "%s/%s" % (base_outdir, experiment_name)
        tmpdir = "%s/%s" % (base_tmpdir, experiment_name)
        cmds.append(make_cmd(args, outdir, tmpdir, tracer, requests, "0", True))
      else:
        for samplerate in samplerates:
          experiment_name = "openloop-%d-%s-%s" % (rate, tracer, samplerate)
          outdir = "%s/%s" % (base_outdir, experiment_name)
          tmpdir = "%s/%s" % (base_tmpdir, experiment_name)
          cmds.append(make_cmd(args, outdir, tmpdir, tracer, requests, samplerate, True))

  # Then do closed loops
  for requests in closedloops:
    concurrency = int(requests) * int(args.clients)
    for tracer in tracers:
      if tracer == "none":
        experiment_name = "closedloop-%d-notracing" % (concurrency, )
        outdir = "%s/%s" % (base_outdir, experiment_name)
        tmpdir = "%s/%s" % (base_tmpdir, experiment_name)
        cmds.append(make_cmd(args, outdir, tmpdir, tracer, requests, "0", False))
      else:
        for samplerate in samplerates:
          experiment_name = "closedloop-%d-%s-%s" % (concurrency, tracer, samplerate)
          outdir = "%s/%s" % (base_outdir, experiment_name)
          tmpdir = "%s/%s" % (base_tmpdir, experiment_name)
          cmds.append(make_cmd(args, outdir, tmpdir, tracer, requests, samplerate, False))
  
  return cmds

def run_experiments(args):
  cmds = make_cmds(args)
  print("Run %d experiments?  Total duration %ds." % (len(cmds), len(cmds) * (10+args.duration)))
  print("Press <return> to continue or CTRL-C to abort")
  input()

  for i, cmd in enumerate(cmds):
    print("Experiment %d/%d" % (i+1, len(cmds)))
    print(" ".join(cmd))
    p = subprocess.Popen(cmd)
    p.wait()
    time.sleep(5)


# def process_output(outdir):
#     df = None
#     for thread in threads:
#         for payload_size in payload_sizes:
#             for buffer_size in buffer_sizes:
#                 filename = "%s/%dthreads_%dpayload_%dbufsize.out" % (outdir, thread, payload_size, buffer_size)
#                 with open(filename, "r") as f:
#                     lines = f.readlines()
#                 headerline = [l.strip() for l in lines if l.startswith("headers:")][0]
#                 datalines = [l.strip() for l in lines if l.startswith("data:")]
#                 datalines = datalines[int(len(datalines)/2):len(datalines)-1]
#                 headers = headerline.split("\t")[1:]
#                 data = [l.split("\t")[1:] for l in datalines]
#                 rows = [dict(zip(headers, d)) for d in data]
#                 for row in rows:
#                     row["thread"] = thread
#                     row["payload_size"] = payload_size
#                     row["buffer_size"] = buffer_size
#                 if df is None:
#                     df = pd.DataFrame(rows)
#                 else:
#                     df = df.append(rows)
#     df = df.apply(pd.to_numeric)
#     return df




if __name__ == '__main__':
    args = parser.parse_args()
    run_experiments(args)
    # df = process_output(args.outdir)
    # df["total_released"] = df["null_released"]+df["pool_released"]
    # df["released_bytes"] = df["total_released"] * df["buffer_size"]
    # df["goodput_bufs"] = df["pool_released"] * (df["traces"] - df["invalidtraces"]) / df["traces"]
    # df["goodput_bytes"] = df["released_bytes"] * (df["traces"] - df["invalidtraces"]) / df["traces"]
    # means = df.groupby(["thread", "payload_size", "buffer_size"])[["traces", "invalidtraces", "tracepoints", "bytes", "null_released", "pool_released", "total_released", "released_bytes", "goodput_bufs", "goodput_bytes"]].mean()


    # # means = df.groupby("thread")[["begin", "tracepoint", "end"]].mean()
    # means.to_csv("scatter2.out")