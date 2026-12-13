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
    patch \
    curl \
    m4 \
    scons \
    libzmq3-dev \
    libspdlog-dev \
    libfmt-dev \
    libgtest-dev \
    libyaml-cpp-dev \
    && rm -rf /var/lib/apt/lists/*

COPY third_party/cppzmq/zmq.hpp /usr/local/include/zmq.hpp

WORKDIR /workspace
COPY requirements.txt /tmp/ubsim-preview-requirements.txt
RUN python3 -m venv /opt/venv && \
    /opt/venv/bin/pip install --no-cache-dir -r /tmp/ubsim-preview-requirements.txt
ENV PATH="/opt/venv/bin:${PATH}"

# Source code is bind-mounted by Compose and built inside the running container.

CMD ["bash"]
