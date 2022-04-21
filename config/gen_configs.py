import math
import json

FACTOR = 0.4
ROOT_FACTOR = 5

# todo: separate the server list into a config file
SERVERS = {'brain15': 48, 'brain16': 48, 'brain17': 48, 'brain18': 48, 'brain19': 48,
           'brain20': 48, 'brain21': 48, 'brain22': 48, 'brain24': 48, 'brain25': 48,
           'pinky11': 16, 'pinky12': 16}
# pinky09 is for client and pinky10 (139.19.171.33) is for collectors

# write the buffer size setting to the config file
# \" echo -en \\\"cap 25000\\nbuf_length 4096\\naddr 127.0.0.1\\nport 5050\\nlc_addr 127.0.0.1\\nlc_port 5252\\nr_addr 127.0.0.1\\nr_port 5253\\npayload 1000\\nretroactive_sampling_percentage 1.0\\nhead_sampling_probability 0.0\\\" > /etc/hindsight_conf/default.conf;\

TMUX = """

export BENCH_LOG_PATH=$HOME/hindsight-grpc/config/alibaba/benchmark.log

send() {
    tmux send "$1" ENTER;
}

server_setup () {
    tmux select-pane -t $1
    send "ssh $2"
    send "docker load -i ~/docker_images/tracer_image.tar"
}

server_hindsight () {
    extra_l=0
    extra_s=0
    rate=0
    delay=0

    if [ $4 = "hs_faulty" ]
    then
        if [ $6 != 0 ]
        then
            extra_l=0.5
            extra_s=0.001
        fi
        n=-n
        rate=1
        tracer=hindsight
    else
        extra=0
        tracer=$4
        n=
    fi

    if [ $4 = "hs_event" ]
    then
        delay=0
        tracer=hindsight
    fi

    send "docker run -it -v ${HOME}/hindsight-grpc/config/alibaba:/config/ \\
        -d --name $1 -p $2:$2 -p $3:$3 --shm-size=2gb --rm tracer bash -c \\
        \\"cd build; ./server -a /config/sub_alibaba_addresses.json \\
            -t /config/sub_alibaba_topology.json \\
            -x $tracer -c $5 --trigger=6:$6 --trigger=7:$extra_l --trigger=8:$extra_s -i $7 $n $1 \\
            & sleep 5; cd /root/hindsight/agent/; \\
        go run cmd/agent2/main.go -lc pinky10:5252 -r pinky10:5253 \\
            -serv $1 -port $3 -host $8 -rate $rate -delay $delay\\""
}

server_run () {
    tmux select-pane -t $1
    if [ $2 = "gateway__" ]
    then
        trigger=$6
    else
        trigger=0
    fi
    if [ $4 = "hindsight" ] || [ $4 = "ot-hindsight" ] || [ $4 = "hs_faulty" ] || [ $4 = "hs_event" ]
    then
        server_hindsight $2 $3 $9 $4 $5 $trigger $7 $10
    else
        if [ -z $11 ]
        then
            send "docker run -it -v ${HOME}/hindsight-grpc/config/alibaba:/config/ \\
                -d --name $2 -p $3:$3 --rm tracer bash -c \\
                \\"cd build; ./server -a /config/sub_alibaba_addresses.json \\
                -t /config/sub_alibaba_topology.json -h pinky10 \\
                -x $4 -c $5 --trigger=6:$trigger -i $7 -p $8 $2 \\""
        else
            # set a bandwidth limitation
            # send "docker run -it -v ${HOME}/hindsight-grpc/config/alibaba:/config/ \\
            #     -d --name $2 -p $3:$3 --rm --cap-add=NET_ADMIN tracer bash -c \\
            #     \\"tc qdisc add dev eth0 root handle 1: cbq avpkt 1000 bandwidth 1000mbit; \\
            #     tc class add dev eth0 parent 1: classid 1:1 cbq rate 80mbit allot 1500 prio 5 bounded isolated; \\
            #     tc filter add dev eth0 parent 1: protocol ip prio 16 u32 match ip dst 139.19.171.33 flowid 1:1; \\
            #     cd build; ./server -a /config/sub_alibaba_addresses.json \\
            #     -t /config/sub_alibaba_topology.json -h pinky10 \\
            #     -x $4 -c $5 --trigger=6:$trigger -i $7 -p $8 $2 \\""
            send "docker run -it -v ${HOME}/hindsight-grpc/config/alibaba:/config/ \\
                -d --name $2 -p $3:$3 --rm tracer bash -c \\
                \\"cd build; ./server -a /config/sub_alibaba_addresses.json \\
                -t /config/sub_alibaba_topology.json -h pinky10 \\
                -x $4 -c $5 --trigger=6:$trigger -i $7 -p $8 -s $2 \\""
        fi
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

grpc_client () {
    docker run --name client -it  -v ${HOME}/hindsight-grpc/config/alibaba:/config/ --rm tracer bash
}

otel_collector () {
	cd ~/opentelemetry-collector-contrib/bin
    ./otelcontribcol_linux_amd64 --config ~/hindsight-grpc/config/alibaba/sub_alibaba_otel_config.yaml 2>&1 | tee temp.log
}

hs_collector () {
    cd ~/hindsight-grpc/build/
    docker run -it --name hs_collector -p 5253:5253 -v ${PWD}/hindsight_traces:/root/hindsight/hindsight_traces --rm hs_collector
}

hs_coordinator () {
    cd ~/hindsight-grpc/build/
    docker run -it --name hs_coordinator -p 5252:5252 -v ${PWD}/breadcrumbs:/root/hindsight/breadcrumbs --rm hs_coordinator
}

docker_build() {
    if [ $3 = "no" ]
    then
        cache=--no-cache
    else
        cache=
    fi
    DOCKER_BUILDKIT=1 docker build --ssh default -f ~/hindsight-grpc/docker/$1 -t $2 $cache ~/
    docker save -o ~/docker_images/$2_image.tar $2
}

docker_tracer() {
    docker_build DockerfileTracer tracer $1
}

docker_hs_collector() {
    docker_build DockerfileHindsightCollector hs_collector $1
}

docker_hs_coordinator() {
    docker_build DockerfileHindsightCoordinator hs_coordinator $1
}

docker_otel_collector() {
    docker_build DockerfileOtelCollector otel_collector $1
}

setup_others () {
    tmux select-pane -t 0
    send "ssh pinky09"
    send "docker load -i ~/docker_images/tracer_image.tar"
    send "grpc_client"
    send "cd build"

    tmux select-pane -t 1
    send "ssh pinky10"

    tmux select-pane -t 2
    send "ssh pinky10"
    send "docker load -i ~/docker_images/hs_collector_image.tar"

    tmux select-pane -t 3
    send "ssh pinky10"
    send "docker load -i ~/docker_images/hs_coordinator_image.tar"
}

setup_all () {
    tmux select-pane -t 0
    send "ssh pinky09"
    send "setup_others"

    tmux select-pane -t 1
    send "ssh pinky10"
    send "kill_servers"
    send "setup_servers"
}

log_net () {
    tmux select-pane -t $1
    send "echo net_stat >> $BENCH_LOG_PATH"
    send "cat /proc/net/dev | grep bond0 | cut -d' ' -f3 >> $BENCH_LOG_PATH"
}

run_collectors () {
    if [ $1 = "hindsight" ]
    then
        tmux select-pane -t 2
        send "hs_collector"
        tmux select-pane -t 3
        send "hs_coordinator"
        log_net 1
    else
        tmux select-pane -t 1
        send "otel_collector"
        log_net 2
    fi
}

run_bench () {
    sample=1
    limit=10000

    tmux select-pane -t 0
    if [ $1 = "ot-jaeger-head-1" ]
    then
        sample=0.01
    elif [ $1 = "ot-jaeger-head-10" ]
    then
        sample=0.1
    elif [ $1 = "hs_faulty" ]
    then
        limit=10000
    fi
    send "./client -a /config/sub_alibaba_addresses.json \\
        -t /config/sub_alibaba_topology.json \\
        -o -c 20 -r $2 -l $limit -s $sample gateway__ 2>&1 | tee temp.log"

    sleep $4
    # make sure that the client was turned down
    # send C-c
    send "tail -n 4 temp.log >> /config/benchmark.log"

    if [ $1 = "none" ]
    then
        :
    elif [ $1 = "hindsight" ] || [ $1 = "hs_faulty" ]
    then
        log_net 1
        tmux select-pane -t 2
        send C-c
        sleep 10
        if [ $1 = "hs_faulty" ]
        then
            extract=20
        else
            extract=5
        fi
        send "./process hindsight_traces | head -n $extract >> $BENCH_LOG_PATH"
        tmux select-pane -t 3
        send C-c
        sleep 5
        send "cp ./breadcrumbs breadcrumbs_$1_$2_$3"
    else
        log_net 2
        tmux select-pane -t 1
        send C-c
        sleep 5
        send "python parse.py < temp.log >> $BENCH_LOG_PATH"
    fi
}

run_all () {
    for j in {1..5}
    do
        for i in {50..700..50}
        do
            for tracer in none ot-jaeger-head-1 ot-jaeger-head-10 hindsight ot-jaeger ot-jaeger-simple
            do
                tmux select-pane -t 1
                send "kill_servers"
                sleep 20

                let "throughput = $i * 20 "
                echo "bench $tracer with setting $throughput" >> $BENCH_LOG_PATH

                if [ $tracer != "none" ]
                then
                    tmux select-pane -t 0
                    send "run_collectors $tracer"
                    sleep 5
                fi

                tmux select-pane -t 1
                let "wait = 10000 / $i + 50"
                if [ $tracer = "ot-jaeger-simple" ]
                then
                    let "wait = wait + 50"
                    send "deploy_servers ot-jaeger 1024 0.01 simple"
                elif [ $tracer = "ot-jaeger-head-1" ] || [ $tracer = "ot-jaeger-head-10" ] || [ $tracer = "ot-jaeger" ]
                then
                    send "deploy_servers ot-jaeger 1024 0.01"
                else
                    send "deploy_servers $tracer 1024 0.01"
                    sleep 50
                fi

                if [ $tracer != "none" ]
                then
                    sleep 30
                fi

                tmux select-pane -t 0
                send "run_bench $tracer $i $j $wait"

                if [ $tracer != "none" ]
                then
                    let "wait = wait + 20"
                fi
                sleep $wait
            done
        done
    done
}


run_faulty () {
    for i in {50..1400..50}
    do
        tmux select-pane -t 1
        send "kill_servers"
        sleep 20

        let "throughput = $i * 20"
        echo "bench hs_faulty with setting $throughput" >> $BENCH_LOG_PATH

        tmux select-pane -t 0
        send "run_collectors hindsight"
        sleep 5

        tmux select-pane -t 1
        send "deploy_servers hs_faulty 1024 0.01"
        sleep 70

        tmux select-pane -t 0
        let "wait = 10000 / $i + 15"
        send "run_bench hs_faulty $i 0 $wait"
        let "wait = wait + 20"
        sleep $wait
    done
}

"""

# directly change the policy in the generated config file
OTEK_CONFIG = """
receivers:
__jaegers__

processors:
  tail_sampling:
    decision_wait: 30s
    num_traces: 500000
    policies: [
        # current implementation is OR combination
        # the trace will get sampled if any policy is triggered
        # { name: always_sample, type: always_sample },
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
        # sample triggered traces
        {
          name: numeric_attribute,
          type: numeric_attribute,
          numeric_attribute: {key: "Trigger", min_value: 0}
        },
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


def mapping_services(service_pair, root):
    server_plan = {s: {} for s in SERVERS}

    cores_all = sum(SERVERS.values())
    service_all = sum([i[1] for i in service_pair])

    for service, estimation in service_pair[::-1]:
        server_pairs = sorted(SERVERS.items(), key=lambda item: item[1])
        servers = [i[0] for i in server_pairs]
        quota = [i[1] for i in server_pairs]

        needed_cores = math.ceil(estimation / service_all * cores_all * FACTOR)
        if service == root:
            # extra resources for root service
            needed_cores *= ROOT_FACTOR
        # needed_cores = round(estimation / service_all * cores_all * FACTOR)
        if service == "gateway__":
            continue
        assert sum(quota) >= needed_cores and "resource shortage"

        # no more than 8 instance per service
        for dup in range(1, 8):
            if min(quota[-dup:]) >= int(needed_cores/dup):
                for i, s in enumerate(servers[-dup:]):
                    server_plan[s][service] = int(needed_cores / dup)
                    if service == root:
                        # place the gateway service with the root service on the same machine
                        server_plan[s]["gateway__"] = 0
                    SERVERS[s] -= server_plan[s][service]
                break
        else:
            assert False and "failed to allocate sufficient resources"

    print("{:.2f}% of cores are allocated".format(
        (1 - sum(SERVERS.values()) / cores_all) * 100))
    return server_plan


def write_configs(server_plan):
    sub_addr = []
    pointer = 0
    otel_port = 6832

    setup_servers = ""
    deploy_servers = ""
    kill_servers = ""
    jaegers = ""
    receivers = []

    service_entry = {}

    for server in server_plan:
        port = 50050
        agent_port = 5050
        for service in server_plan[server]:
            instance_id = 0
            if service in service_entry:
                instance_id = len(
                    sub_addr[service_entry[service]]["instances"])
                sub_addr[service_entry[service]]["instances"].append(
                    {"hostname": server, "port": str(port), "agent_port": str(agent_port)})
            else:
                sub_addr.append({"name": service, "deploy_addr": "0.0.0.0", "instances": [
                                {"hostname": server, "port": str(port), "agent_port": str(agent_port)}]})
                service_entry[service] = len(service_entry)
            deploy_servers += "\tserver_run {} {} {} {} {} {} {} {} {} {} {}\n".format(
                pointer, service, port, "$1", "$2", "$3", instance_id, otel_port, agent_port, server, "$4")
            jaegers += jaeger.format(otel_port, otel_port)
            receivers.append("jaeger/"+str(otel_port))
            port += 1
            agent_port += 1
            otel_port += 1
        setup_servers += "\tserver_setup {} {}\n".format(pointer, server)
        kill_servers += "\ttmux select-pane -t {};\tsend \"docker stop \$(docker ps -a -q)\"\n".format(
            pointer)
        pointer += 1

    tmux = TMUX.replace("__setup__", setup_servers)
    tmux = tmux.replace("__deploy__", deploy_servers)
    tmux = tmux.replace("__kill__", kill_servers)
    otel_config = OTEK_CONFIG.replace("__jaegers__", jaegers)
    otel_config = otel_config.replace("__receivers__", ",".join(receivers))

    with open("alibaba/sub_alibaba_addresses.json", "w") as f:
        json.dump({"addresses": sub_addr}, f, indent=2)

    with open("alibaba/tmux_launch.sh", "w") as f:
        f.write(tmux)

    with open("alibaba/sub_alibaba_otel_config.yaml", "w") as f:
        f.write(otel_config)
