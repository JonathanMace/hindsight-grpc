import pandas as pd

traversal = {i: {} for i in range(1000, 15001, 1000)}

for setting in range(50, 751, 50):
    for r in range(1, 5):
        try:
            with open("../build/breadcrumbs_hindsight_{}_{}".format(setting, r)) as f:
                lines = f.readlines()
                assert lines[0] == "t,queue,total_agents,dissemination_time_ms\n"

                dissemination_time = []
            for l in lines[1:]:
                agent, time = [int(i) for i in l.split(',')[2:4]]
                time = 0.5 if time == 0 else time
                if agent in traversal[setting * 20]:
                    traversal[setting * 20][agent].append(time)
                else:
                    traversal[setting * 20][agent] = [time]
        except:
            pass
traversal = {k: {a: sum(l)/len(l) for a, l in v.items()}
             for k, v in traversal.items()}

indices = [i for i in range(1, 51)]
to_excel = {k: [v[i] if i in v else 0 for i in indices]
            for k, v in traversal.items()}

df = pd.DataFrame(data=to_excel, index=indices)
df.to_excel('alibaba/breadcrumbs.xlsx')


traversal = {i: {} for i in range(1000, 28001, 1000)}

for setting in range(50, 1401, 50):
    try:
        with open("../build/breadcrumbs_hs_faulty_{}_0".format(setting)) as f:
            lines = f.readlines()
            assert lines[0] == "t,queue,total_agents,dissemination_time_ms\n"

            dissemination_time = []
        for l in lines[1:]:
            agent, time = [int(i) for i in l.split(',')[2:4]]
            if agent in traversal[setting * 20]:
                traversal[setting * 20][agent].append(time)
            else:
                traversal[setting * 20][agent] = [time]
    except:
        pass
traversal = {k: {a: sum(l)/len(l) for a, l in v.items()}
             for k, v in traversal.items()}

max_agents = max([i for v in traversal.values() for i in v])
assert max_agents <= 50

indices = [i for i in range(1, 51)]
to_excel = {k: [v[i] if i in v else 0 for i in indices]
            for k, v in traversal.items()}

df = pd.DataFrame(data=to_excel, index=indices)
df.to_excel('alibaba/breadcrumbs_faulty.xlsx')
