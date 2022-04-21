import pandas as pd
import sys
import re

data_dict = {m: {t: {i: [] for i in range(1000, 15001, 1000)}
                 for t in ["hindsight", "ot-jaeger", "ot-jaeger-simple", "ot-jaeger-head-1", "ot-jaeger-head-10", "none"]}
             for m in ["complete_throughput", "complete_rate", "extra_bandwidth", "avg_latency", "achieved_throughput"]}

lines = sys.stdin.readlines()
index = 0
while index < len(lines):
    parts = lines[index].split()
    if len(parts) <= 1:
        index += 1
        continue
    if parts[0] != "bench":
        index += 1
        # print("error processing line", index, lines[index])
        continue

    tracer = parts[1]
    bound_throughput = int(parts[-1])

    if tracer == "hs_faulty":
        index += 1
        continue

    if tracer == "none":
        try:
            assert "Duration:" in lines[index+1]
            assert "Total requests:" in lines[index+2]
            throughput = float(
                re.match("overall throughput: (.*) requests/s", lines[index+3]).group(1))
            latency = re.match(
                "Average / Max / Min latency of a request is: (.*)/(.*)/(.*) ms", lines[index+4])
            avg_, min_, max_ = latency.groups()
            bandwidth = 0
            index += 5
        except:
            index += 1
            continue
    else:
        try:
            assert "net_stat" in lines[index+1]
            net_start = int(lines[index+2])
            assert "Duration:" in lines[index+3]
            assert "Total requests:" in lines[index+4]
            throughput = float(
                re.match("overall throughput: (.*) requests/s", lines[index+5]).group(1))
            latency = re.match(
                "Average / Max / Min latency of a request is: (.*)/(.*)/(.*) ms", lines[index+6])
            avg_, min_, max_ = latency.groups()
            assert "net_stat" in lines[index+7]
            net_traffic = int(lines[index+8]) - net_start
            est_time = 200000 / throughput
            # MBytes/s
            bandwidth = net_traffic / est_time / 1024 / 1024
            index += 9
        except:
            index += 1
            continue

    data_dict["extra_bandwidth"][tracer][bound_throughput].append(bandwidth)
    data_dict["avg_latency"][tracer][bound_throughput].append(float(avg_))
    data_dict["achieved_throughput"][tracer][bound_throughput].append(
        throughput)

    if "hindsight" == tracer:
        try:
            assert "Processing hindsight_traces" in lines[index]
            assert "buffers from hindsight_traces" in lines[index+1]
            # todo: get the trigger counts for hindsight as well
            triggered = collected = int(
                re.match("(.*) traces total", lines[index+2]).group(1))
            assert "Trigger" in lines[index+3]
            completed = int(lines[index+4].split()[3])
        except:
            continue
        index += 5
    else:
        try:
            collected = int(
                re.match("collected traces: (.*)", lines[index]).group(1))
            completed = int(
                re.match("captured complete traces: (.*)", lines[index+1]).group(1))
            triggered = int(
                re.match("triggered requests (.*)", lines[index+2]).group(1))
            processed = float(
                re.match("processing time (.*)", lines[index+3]).group(1))
            est_time = max(est_time, processed)
        except:
            continue
        index += 4

    data_dict["complete_throughput"][tracer][bound_throughput].append(
        completed / est_time)
    data_dict["complete_rate"][tracer][bound_throughput].append(
        completed/triggered)


# print('complete_throughput', data_dict['complete_throughput'])
# print('complete_rate', data_dict['complete_rate'])
# print('extra_bandwidth', data_dict['extra_bandwidth'])
# print('avg_latency', data_dict['avg_latency'])


def avg(data):
    if len(data) == 0:
        return 0
    return float(sum(data)) / len(data)


def write_to_excel(name):
    to_excel = {t: [avg(v) for v in d.values()]
                for t, d in data_dict[name].items() if t != "hs_faulty"}
    indices = [i for i in range(1000, 15001, 1000)]

    df = pd.DataFrame(data=to_excel, index=indices)
    df.to_excel('alibaba/' + name + '.xlsx')


for name in data_dict:
    write_to_excel(name)
