import json

CALL_MAP = {}
API_EXEC = {}
REACHED_API = set()
P_THRESOLD = 1/1000000
NUM_SERVICES = 80


def expected_api_complete(data, root=None):
    # completion time (includes waiting for child call) of each API
    # todo: pruning non-reachable APIs out
    api_names = [service["name"]+api["name"]
                 for service in data for api in service["apis"]]
    api_expected = {i: API_EXEC[i] for i in api_names}

    sum_api_exec = 0
    while sum(api_expected.values()) - sum_api_exec > 1:
        sum_api_exec = sum(api_expected.values())
        for service in data:
            for api in service["apis"]:
                api_name = service["name"] + api["name"]
                if api_name not in REACHED_API:
                    # this api is not or rarely reached
                    continue
                expected = API_EXEC[api_name]
                for child in api["children"]:
                    child_name = child["service"] + child["api"]
                    assert child_name in api_expected
                    expected += child["probability"] * \
                        api_expected[child_name] / 100
                api_expected[api_name] = expected
    if root:
        api_expected = {k: api_expected[k] for k in api_expected if root in k}
    return dict(sorted(api_expected.items(), key=lambda item: item[1]))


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
                child_services = [call_map[child["service"]]
                                  [child["api"]] for child in api["children"]]
                call_map[service["name"]][api["name"]] = set.union(
                    call_map[service["name"]][api["name"]], *child_services)


def expected_execution(root, data):
    import queue
    call_map = {}
    traverse_queue = queue.Queue()
    for service in data:
        call_map[service["name"]] = {}
        for api in service["apis"]:
            call_map[service["name"]][api["name"]] = {
                "expect": 0, "children": api["children"]}

    p = 1 / len(call_map[root])
    for api in call_map[root]:
        call_map[root][api]["expect"] = p * API_EXEC[root + api]
        traverse_queue.put((p, root, api))

    while not traverse_queue.empty():
        p, service, api = traverse_queue.get()
        REACHED_API.add(service+api)
        for child in call_map[service][api]["children"]:
            p_child = child["probability"] / 100 * p
            call_map[child["service"]][child["api"]
                                       ]["expect"] += p_child * API_EXEC[service + api]
            if p_child > P_THRESOLD:
                traverse_queue.put((p_child, child["service"], child["api"]))

    services = {s: sum([call_map[s][a]["expect"]
                       for a in call_map[s]]) for s in call_map}
    return sorted(services.items(), key=lambda item: item[1])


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
            print("root service is {} with {} dependent services".format(root, n))
            service_set = set.union(*list(CALL_MAP[root].values()))
            assert(len(service_set) == n)
            break

    sub_topo = []
    for service in data:
        if service["name"] not in service_set:
            continue
        if service["name"] == root:
            gateway_service = {"name": "gateway__",
                               "apis": [{"exec": 0, "name": api["name"],
                                         "children": [{"api": api["name"],
                                                       "probability": 100, "service": root}]}
                                        for api in service["apis"]]}
            sub_topo.append(gateway_service)
        sub_topo.append(service)
    with open("alibaba/sub_alibaba_topology.json", "w") as f:
        json.dump({"services": sub_topo}, f, indent=2)

    services_execution = expected_execution(root, sub_topo)
    # print("expected average request latency", sum(
    #     expected_api_complete(sub_topo, root).values()) / len(CALL_MAP[root]))
    # print("expected execution of each service", services_execution)

    from gen_configs import mapping_services, write_configs

    server_plan = mapping_services(services_execution, root)
    write_configs(server_plan)
