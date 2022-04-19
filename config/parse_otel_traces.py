import sys
import re
import json

# TIME_INTERVAL = 30
TIME_INTERVAL = 0
TRIGGERS_MIN = {}
TRIGGERS_MAX = {}

timestamps = []
for line in sys.stdin:
    parts = line.split()
    if len(parts) <= 1:
        continue
    if parts[1] == "INFO":
        timelog = re.split('[T:+]', parts[0])
        timestamp = 3600*int(timelog[1]) + 60 * \
            int(timelog[2]) + float(timelog[3])
        timestamps.append(timestamp)
overall_time = timestamps[-1] - timestamps[0] + TIME_INTERVAL

with open("gateway.json", 'r') as f:
    traces = f.read()

new_traces = []
# filter out useless traces
for t in traces.split('\n'):
    if "Trigger" in t:
        new_traces.append(t)
traces = json.loads('[' + ','.join(new_traces) + ']')

calling_child = {"HindsightGRPC/ChildCall": ["Making child RPC call"],
                 "HindsightGRPC/Exec/Process": ["Awaiting Child Responses", "Not making child calls"],
                 "HindsightGRPC/ChildCall/Prepare": ["Child RPC call initiated"]}
child_events = {"Making child RPC call": 0,
                "Awaiting Child Responses": 0,
                "Not making child calls": 0,
                "Child RPC call initiated": 0}


def process_span(span):
    name = span["name"]
    keys = [a["key"] for a in span["attributes"]]
    if "Trigger" in keys:
        trigger_count = int(
            span["attributes"][keys.index("Trigger")]["value"]["stringValue"])
        local_address = span["attributes"][keys.index(
            "LocalAddress")]["value"]["stringValue"]
        if local_address not in TRIGGERS_MAX:
            TRIGGERS_MAX[local_address] = trigger_count
            TRIGGERS_MIN[local_address] = trigger_count
        else:
            TRIGGERS_MAX[local_address] = max(
                TRIGGERS_MAX[local_address], trigger_count)
            TRIGGERS_MIN[local_address] = min(
                TRIGGERS_MIN[local_address], trigger_count)
    if name in calling_child:
        events = [a["value"] for i in span["events"] for a in i["attributes"]]
        for e in calling_child[name]:
            child_events[e] += [j for i in events for j in i.values()].count(e)


complete_trace = 0
num_traces = len(traces)
for t in traces:
    num_spans = 0
    child_events = {k: 0 for k in child_events}
    for s in t["resourceSpans"]:
        assert len(s["instrumentationLibrarySpans"]) == 1

        # for simple span processor, there is only one span in it
        # assert len(s["instrumentationLibrarySpans"][0]["spans"]) == 1
        for span in s["instrumentationLibrarySpans"][0]["spans"]:
            process_span(span)
            num_spans += 1
    num_child = child_events["Making child RPC call"]

    if num_child == child_events["Child RPC call initiated"] \
            and child_events["Awaiting Child Responses"] + child_events["Not making child calls"] == num_child + 1 \
            and num_spans == num_child * 6 + 4:
        complete_trace += 1
    else:
        # print(t["resourceSpans"])
        pass

print("collected traces:", num_traces)
print("captured complete traces:", complete_trace)
# print("triggered requests", sum(
#     [TRIGGERS_MAX[i] - TRIGGERS_MIN[i] for i in TRIGGERS_MAX]))
print("triggered requests", sum(TRIGGERS_MAX.values()))
print("processing time", overall_time)
