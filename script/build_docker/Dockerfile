ARG UBUNTU_BASE=ubuntu:24.04
FROM ${UBUNTU_BASE}

ARG HTTP_PROXY
ARG HTTPS_PROXY
ENV HTTP_PROXY=${HTTP_PROXY}
ENV HTTPS_PROXY=${HTTPS_PROXY}
ENV http_proxy=${HTTP_PROXY}
ENV https_proxy=${HTTPS_PROXY}

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    ninja-build \
    pkg-config \
    python3 \
    python3-pip \
    python3-venv \
    python3-dev \
    git \
    curl \
    m4 \
    scons \
    libzmq3-dev \
    libspdlog-dev \
    libfmt-dev \
    libgtest-dev \
    && rm -rf /var/lib/apt/lists/*

ARG CPPZMQ_VERSION=v4.10.0
RUN if [ ! -f /usr/include/zmq.hpp ]; then \
      git clone --depth 1 --branch "${CPPZMQ_VERSION}" https://github.com/zeromq/cppzmq.git /tmp/cppzmq && \
      install -D -m 0644 /tmp/cppzmq/zmq.hpp /usr/local/include/zmq.hpp && \
      rm -rf /tmp/cppzmq; \
    fi

WORKDIR /workspace
COPY requirements.txt /tmp/ubsim-preview-requirements.txt
RUN python3 -m venv /opt/venv && \
    /opt/venv/bin/pip install --no-cache-dir -r /tmp/ubsim-preview-requirements.txt
ENV PATH="/opt/venv/bin:${PATH}"

COPY . /workspace
RUN find /workspace -type f -name '*.sh' -exec sed -i 's/\r$//' {} + && \
    cmake -S /workspace -B /workspace/build \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_RUNTIME_OUTPUT_DIRECTORY=/workspace/bin \
      -DCMAKE_ARCHIVE_OUTPUT_DIRECTORY=/workspace/bin \
      -DCMAKE_LIBRARY_OUTPUT_DIRECTORY=/workspace/bin && \
    cmake --build /workspace/build --target ubsim --parallel

CMD ["bash"]
