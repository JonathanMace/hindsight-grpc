import json
import os
import shutil
import argparse

parser = argparse.ArgumentParser(description='Generate hindsight config files')
parser.add_argument('-o', "--output", metavar="STR", type=str, default="./hindsight_conf/", help='Output Dir')
parser.add_argument('-s', "--buffer_size", metavar="NUM", type=str, default="4096", help='Buffer size')
parser.add_argument('-c', "--buffer_count", metavar="NUM", type=str, default="25000", help='Buffer Count')

if __name__ == '__main__':
	args = parser.parse_args()

	# Load topology file
	f = open("config/example_topology.json")
	data = json.load(f)
	data = data["services"]

	# Refresh config file output dir
	isOutDirExists = os.path.isdir(args.output)
	if isOutDirExists:
		shutil.rmtree(args.output)
	os.makedirs(args.output)

	# Generate config files for each service. Assign agent ports from 5050. TODO: check potential port conflict if we have too much services
	agent_port = 5050

	for i in range(len(data)):
		item = data[i]
		name = item["name"]
		print(name)

		out = open(args.output+name+".conf", "w")
		out.write("cap " + args.buffer_count + "\n")
		out.write("buf_length " + args.buffer_size + "\n")
		out.write("addr 0.0.0.0\n")
		out.write("port "+str(agent_port)+"\n")
		agent_port += 1
		out.write("lc_addr 0.0.0.0\n")
		out.write("lc_port 5252\n")
		out.write("r_addr 0.0.0.0\n")
		out.write("r_port 5253\n")

		out.close()