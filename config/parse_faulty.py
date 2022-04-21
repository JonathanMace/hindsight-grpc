from tokenize import group
import pandas as pd
import sys
import re

data_dict = {m: {t: {i: [] for i in range(1000, 28001, 1000)}
                 for t in ["trigger001", "trigger050", "trigger0001"]}
             for m in ["hs_complete_throughput", "hs_complete_rate"]}

throughput_dict = {i: [] for i in range(1000, 28001, 1000)}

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

    print(lines[index])

    assert "bench hs_faulty with setting" in lines[index]

    bound_throughput = int(parts[-1])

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

    print(throughput)
    throughput_dict[bound_throughput].append(throughput)

    try:
        assert "Processing hindsight_traces" in lines[index]
        assert "buffers from hindsight_traces" in lines[index+1]
        collected = int(
            re.match("(.*) traces total", lines[index+2]).group(1))
        assert "Trigger" in lines[index+3]
        completed = int(lines[index+4].split()[3])

        mapping = {"6": "trigger001", "7": "trigger050", "8": "trigger0001"}
        mapping_expect = {"6": 2000, "7": 100000, "8": 200}

        for line in lines[index+5:index+15]:
            splits = line.split()
            if len(splits) < 6 or splits[0] != "All" or splits[5] != "Valid" or splits[1] not in mapping:
                index += 1
                continue

            data_dict["hs_complete_throughput"][mapping[splits[1]]
                                                ][bound_throughput].append(float(splits[3]) / est_time)
            if splits[1] == "7":
                data_dict["hs_complete_rate"][mapping[splits[1]]][bound_throughput].append(
                    float(splits[3]) / mapping_expect[splits[1]])
            else:
                data_dict["hs_complete_rate"][mapping[splits[1]]
                                              ][bound_throughput].append(float(splits[4]))

    except:
        continue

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
                for t, d in data_dict[name].items()}
    indices = [i for i in range(1000, 28001, 1000)]

    df = pd.DataFrame(data=to_excel, index=indices)
    df.to_excel('alibaba/' + name + '.xlsx')


for name in data_dict:
    write_to_excel(name)


to_excel = {"throughput": [avg(v) for v in throughput_dict.values()]}
indices = [i for i in range(1000, 28001, 1000)]

df = pd.DataFrame(data=to_excel, index=indices)
df.to_excel('alibaba/hs_achieved_throughput.xlsx')
