FROM ubuntu:26.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y \
    build-essential \
    make \
    libcpp-httplib-dev \
    libsodium-dev \
    libpqxx-dev \
    libpq-dev \
    libcurl4-openssl-dev \
    libssl-dev \
	nlohmann-json3-dev \
    ca-certificates \
	
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY Makefile .
COPY backend ./backend

RUN make clean && make

ENV PORT=8080

EXPOSE 8080

CMD ["./backend/unitrace"]
