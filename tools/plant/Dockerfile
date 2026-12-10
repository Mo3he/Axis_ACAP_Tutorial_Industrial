# The plant side of the Industrial lessons: the PLC, SCADA and OPC UA tools
# you would otherwise need hardware or a license for. tools/plant.sh builds
# and runs it with Docker or Podman.
FROM docker.io/library/python:3.12-slim
RUN pip install --no-cache-dir pymodbus==3.11.3 asyncua==2.2.0
WORKDIR /plant
COPY *.py ./
ENTRYPOINT ["python", "-u"]
