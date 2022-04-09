import json


CALL_MAP = {}
API_EXEC = {}

# todo: separate the server list into a config file
SERVERS = ["pinky10", "pinky11", "pinky12", "pinky13", "pinky14",
           "pinky15", "pinky16", "pinky17", "pinky18", "pinky19"]

# todo: heterogeneous deployment
NUM_CORES = 16
NUM_SERVICES_PER_SERVER = int(NUM_CORES / 2)
NUM_SERVICES = len(SERVERS) * NUM_SERVICES_PER_SERVER

tmux = """
send() {
    tmux send "$1" ENTER;
}

server_setup () {
    tmux select-pane -t $1
    send "ssh $2"
    send "docker load -i ~/docker_images/tracer_image.tar"
}

server_hindsight () {
    send "docker run -it -v /home/zxie/hindsight-grpc/config/alibaba:/config/ \\
        -d --name $1 --shm-size=2gb -p $2:$2 --rm tracer bash -c \\
        \\"cd build; ./server -x $3 -a /config/sub_alibaba_addresses.json \\
        -t /config/sub_alibaba_topology.json $1 \\
        & cd /root/hindsight/agent/; \\
        go run cmd/agent2/main.go -serv $1 -lc pinky09:5252 -r pinky09:5253\\""
}

server_run () {
    tmux select-pane -t $1
    if [ $4 = "hindsight" ] || [ $4 = "ot-hindsight" ]
    then
        server_hindsight $2 $3 $4
    else
        send "docker run -it -v /home/zxie/hindsight-grpc/config/alibaba:/config/ \\
            -d --name $2 -p $3:$3 --rm tracer bash -c \\
            \\"cd build; ./server -x $4 -c 16 -a /config/sub_alibaba_addresses.json \\
            -t /config/sub_alibaba_topology.json -o pinky09 -p $5 $2\\""
    fi
}

setup_servers () {
__setup__
}

deploy_servers () {
__deploy__
}

kill_servers () {
__kill__
}
"""

# directly change the policy in the generated config file
otel_config = """
receivers:
__jaegers__

processors:
  tail_sampling:
    decision_wait: 10s
    num_traces: 10000000
    policies: [
        # current implementation is OR combination
        # the trace will get sampled if any policy is triggered
        { name: always_sample, type: always_sample },
        # { name: latency, type: latency, latency: { threshold_ms: 100 } },
        # {
        #   name: probabilistic,
        #   type: probabilistic,
        #   probabilistic: { sampling_percentage: 0.1 },
        # },
        # {
        #   name: status_code,
        #   type: status_code,
        #   status_code: { status_codes: [ERROR] },
        # },
        # {
        #   # this one is not well defined
        #   name: rate_limiting,
        #   type: rate_limiting,
        #   rate_limiting: { spans_per_second: 35 },
        # },
    ]

exporters:
  file:
    path: ./gateway.json

  logging:
    loglevel: info
    # number of messages initially logged each second.
    sampling_initial: 5
    # sampling rate after the initial messages are logged (every Mth message is logged)
    sampling_thereafter: 5

service:
  pipelines:
    traces:
      receivers: [__receivers__]
      processors: [tail_sampling]
      exporters: [file, logging]
"""

jaeger = \
    """  jaeger/{}:
    protocols:
      thrift_compact:
        endpoint: 0.0.0.0:{}
"""


def expected_exec(api_exec, data):
    # calculating expected execution time of each api for load balancing
    import copy
    api_expected = copy.deepcopy(api_exec)

    sum_api_exec = 0
    while sum(api_expected.values()) - sum_api_exec > 1:
        sum_api_exec = sum(api_expected.values())
        for service in data:
            for api in service["apis"]:
                api_name = service["name"] + api["name"]
                expected = api_exec[api_name]
                for child in api["children"]:
                    child_name = child["service"] + child["api"]
                    assert child_name in api_exec
                    expected += child["probability"] * \
                        api_expected[child_name] / 100
                api_expected[api_name] = expected
    return api_expected


def service_stat(call_map, get_pairs=False):
    calling = {}
    for service in call_map:
        call_set = set()
        for api in call_map[service]:
            call_set = call_set.union(call_map[service][api])
        calling[service] = len(call_set)
    if get_pairs:
        pairs = sorted(calling.items(), key=lambda item: item[1])
        return [i[0] for i in pairs], [i[1] for i in pairs]
    return sum(calling.values())


def expand_call_map(call_map, data):
    stat = 0
    while service_stat(call_map) - stat > 0:
        stat = service_stat(call_map)
        for service in data:
            for api in service["apis"]:
                for child in api["children"]:
                    call_map[service["name"]][api["name"]] = call_map[service["name"]][api["name"]].union(
                        call_map[child["service"]][child["api"]])


if __name__ == '__main__':
    # Load topology file
    f = open("alibaba_topology.json")
    data = json.load(f)["services"]

    for service in data:
        CALL_MAP[service["name"]] = {}
        for api in service["apis"]:
            CALL_MAP[service["name"]][api["name"]] = {service["name"]}
            api_name = service["name"] + api["name"]
            assert api_name not in API_EXEC
            API_EXEC[api_name] = api["exec"]
            for child in api["children"]:
                CALL_MAP[service["name"]][api["name"]].add(child["service"])

    expand_call_map(CALL_MAP, data)

    service_paris = service_stat(CALL_MAP, True)

    # todo: other approaches to get the subgraph, e.g., pruning nodes with more dependent services than desired
    assert(NUM_SERVICES <= service_paris[1][-1])
    for i, n in enumerate(service_paris[1][::-1]):
        if NUM_SERVICES >= n:
            root = list(service_paris[0])[-i-1]
            print("root service is {} with {} services".format(root, n))
            service_set = set.union(*list(CALL_MAP[root].values()))
            assert(len(service_set) == n)
            break

    sub_topo = []
    for service in data:
        if service["name"] not in service_set:
            continue
        sub_topo.append(service)
    with open("alibaba/sub_alibaba_topology.json", "w") as f:
        json.dump({"services": sub_topo}, f, indent=2)

    sub_addr = []
    service_list = list(service_set)

    pointer = 0
    otel_port = 6832

    setup_servers = ""
    deploy_servers = ""
    kill_servers = ""
    jaegers = ""
    receivers = []
    for server in SERVERS:
        port = 50050
        # todo: heterogeneous deployment
        for service in service_list[pointer*NUM_SERVICES_PER_SERVER:(pointer+1)*NUM_SERVICES_PER_SERVER]:
            sub_addr.append({"name": service, "deploy_addr": "0.0.0.0",
                             "hostname": server, "port": str(port), "agent_port": "5050"})
            deploy_servers += "\tserver_run {} {} {} {} {}\n".format(
                pointer, service, port, "$1", otel_port)
            jaegers += jaeger.format(otel_port, otel_port)
            receivers.append("jaeger/"+str(otel_port))
            port += 1
            otel_port += 1

        setup_servers += "\tserver_setup {} {}\n".format(pointer, server)
        kill_servers += "\ttmux select-pane -t {};\tsend \"docker stop \$(docker ps -a -q)\"\n".format(
            pointer)
        pointer += 1

    tmux = tmux.replace("__setup__", setup_servers)
    tmux = tmux.replace("__deploy__", deploy_servers)
    tmux = tmux.replace("__kill__", kill_servers)
    otel_config = otel_config.replace("__jaegers__", jaegers)
    otel_config = otel_config.replace("__receivers__", ",".join(receivers))

    with open("alibaba/sub_alibaba_addresses.json", "w") as f:
        json.dump({"addresses": sub_addr}, f, indent=2)

    with open("alibaba/tmux_launch.sh", "w") as f:
        f.write(tmux)

    with open("alibaba/sub_alibaba_otel_config.yaml", "w") as f:
        f.write(otel_config)
