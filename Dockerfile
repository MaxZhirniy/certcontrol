FROM ubuntu:26.04 AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ make pkg-config qt6-base-dev libpq-dev libssl-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /build
COPY Makefile ./
COPY src/ ./src/
RUN make -j2 certcontrol-gui

FROM ubuntu:26.04
ARG USER_ID=1000
ARG GROUP_ID=1000
RUN apt-get update && apt-get install -y --no-install-recommends \
    postgresql-18 libpq5 libqt6widgets6 qt6-qpa-plugins fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/* \
    && (getent group "$GROUP_ID" >/dev/null || groupadd -g "$GROUP_ID" certcontrol) \
    && (getent passwd "$USER_ID" >/dev/null || useradd -u "$USER_ID" -g "$GROUP_ID" -m certcontrol) \
    && install -d -o "$USER_ID" -g "$GROUP_ID" -m 700 /var/lib/certcontrol
WORKDIR /opt/certcontrol
COPY --from=build /build/certcontrol-gui ./
COPY src/sql/ ./src/sql/
COPY src/scripts/database.sh ./src/scripts/database.sh
COPY src/scripts/container.sh ./src/scripts/container.sh
ENV LANG=C.UTF-8 \
    CERTCONTROL_PG_HOME=/var/lib/certcontrol \
    CERTCONTROL_PG_BIN=/usr/lib/postgresql/18/bin \
    QT_QPA_PLATFORM=xcb \
    QT_X11_NO_MITSHM=1
USER ${USER_ID}:${GROUP_ID}
ENTRYPOINT ["/opt/certcontrol/src/scripts/container.sh"]
