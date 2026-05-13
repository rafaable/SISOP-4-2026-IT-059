FROM ubuntu:latest

# Install dependencies yang dibutuhkan server
RUN apt-get update && apt-get install -y \
    libfuse2 \
    fuse \
    && rm -rf /var/lib/apt/lists/*

# Set working directory di dalam container
WORKDIR /app

# Copy binary server ke dalam container
COPY server /app/server

# Kasih permission execute ke server
RUN chmod +x /app/server

# Buat folder db (nanti akan di-bind mount dari fuse_mount)
RUN mkdir -p /app/db

# Expose port 9000
EXPOSE 9000

# Jalankan server saat container start
CMD ["/app/server"]
