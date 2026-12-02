FROM ubuntu:24.04

ARG QT_VERSION=6.11.2
ARG AQT_VERSION=3.3.0

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build ccache pkg-config python3 python3-venv \
    ca-certificates curl file patchelf desktop-file-utils \
    libarchive-dev libssl-dev zlib1g-dev libsqlite3-dev libdbus-1-dev libgl1-mesa-dev libegl1-mesa-dev \
    libfontconfig1 libx11-xcb1 libxkbcommon-x11-0 libxcb-cursor0 libxcb-icccm4 \
    libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 \
    libxcb-xinerama0 libxcb-xinput0 libxcb-xfixes0 libxrender1 libxi6 libsm6 libice6 \
    libopengl0 libssl3t64 libwayland-client0 libwayland-cursor0 libwayland-egl1 \
    fonts-dejavu-core xvfb xauth dbus-x11 \
    && rm -rf /var/lib/apt/lists/*

# Ubuntu's libssh predates the channel/key APIs used by the desktop transport.
ARG LIBSSH_VERSION=0.12.2
RUN curl --fail --location "https://www.libssh.org/files/0.12/libssh-${LIBSSH_VERSION}.tar.xz" \
        --output /tmp/libssh.tar.xz \
    && mkdir /tmp/libssh \
    && tar -xf /tmp/libssh.tar.xz --strip-components=1 -C /tmp/libssh \
    && cmake -S /tmp/libssh -B /tmp/libssh/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
        -DWITH_EXAMPLES=OFF -DWITH_SERVER=OFF -DWITH_GSSAPI=OFF -DUNIT_TESTING=OFF \
    && cmake --build /tmp/libssh/build --parallel \
    && cmake --install /tmp/libssh/build \
    && ldconfig \
    && rm -rf /tmp/libssh /tmp/libssh.tar.xz

RUN python3 -m venv /opt/aqt \
    && /opt/aqt/bin/pip install --no-cache-dir "aqtinstall==${AQT_VERSION}" \
    && /opt/aqt/bin/aqt install-qt linux desktop "${QT_VERSION}" linux_gcc_64 \
        --outputdir /opt/Qt --modules qtimageformats qthttpserver qtwebsockets

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    libmtp-dev libusb-1.0-0-dev libvterm-dev && rm -rf /var/lib/apt/lists/*

ENV QMAKE=/opt/Qt/${QT_VERSION}/gcc_64/bin/qmake
ENV PATH=/opt/Qt/${QT_VERSION}/gcc_64/bin:${PATH}
WORKDIR /source
CMD ["./scripts/package-appimage"]
