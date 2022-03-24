import json
import os
import shutil
import argparse

#parser = argparse.ArgumentParser(description='Generate hindsight config files')

def space(i):
	return " "*i

if __name__ == '__main__':
	# args = parser.parse_args()

	# Load topology file
	f = open("config/example_addresses.json")
	data = json.load(f)
	data = data["addresses"]

	# Generate docker compose file
	out = open("docker-compose.yml", "w")

	out.write("version: \"3.7\"\n\nservices:\n")
	volumes = []

	for i in range(len(data)):
		item = data[i]
		name = item["name"]
		port = item["port"]
		if "otel" in name:
			continue
		print(name)
		out.write(space(2)+name+":\n")
		out.write(space(4)+"image: hindsight_grpc:latest\n")
		out.write(space(4)+"build:\n")
		out.write(space(6)+"context: .\n")
		out.write(space(6)+"shm_size: \'2gb\'\n")
		out.write(space(4)+"hostname: "+name+"\n")
		out.write(space(4)+"ports: \n")
		out.write(space(6)+"- "+port+":"+port+"\n")
		out.write(space(4)+"restart: always\n")
		out.write(space(4)+"command: ./server -a ../config/example_addresses.json -t ../config/example_topology.json -x hindsight "+name+"\n")
		out.write(space(4)+"volumes:\n")
		out.write(space(6)+"- "+name+"_volume:/dev/shm\n")
		out.write("\n")

		out.write(space(2)+name+"_agent:\n")
		out.write(space(4)+"image: hindsight_grpc:latest\n")
		out.write(space(4)+"build:\n")
		out.write(space(6)+"context: .\n")
		out.write(space(6)+"shm_size: \'2gb\'\n")
		out.write(space(4)+"hostname: "+name+"_agent\n")
		out.write(space(4)+"restart: always\n")
		out.write(space(4)+"command: /bin/bash -c \'cd /root/hindsight/agent/ && go run cmd/agent2/main.go --serv "+name+"\'\n")
		out.write(space(4)+"volumes:\n")
		out.write(space(6)+"- "+name+"_volume:/dev/shm\n")
		out.write("\n")
	
		volumes.append(name+"_volume")

	out.write("volumes:\n")
	for v in volumes:
		out.write(space(2)+v+":\n")
	out.close()