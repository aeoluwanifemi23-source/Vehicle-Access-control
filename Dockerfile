# Build the dashboard. An empty VITE_API_BASE makes it call the server it was loaded from.
FROM node:22-alpine AS dashboard
WORKDIR /app
COPY vehicle-access-control/frontend/package*.json ./
RUN npm ci
COPY vehicle-access-control/frontend/ ./
RUN VITE_API_BASE= npm run build

# Build the C server.
FROM gcc:14 AS server
WORKDIR /app
COPY vehicle-access-control/backend/ ./
RUN make LDLIBS=-static gate_server

# Keep only what is needed to run.
FROM alpine:3.21
COPY --from=server /app/gate_server /usr/local/bin/gate_server
COPY --from=dashboard /app/dist /srv/dashboard
ENV STATIC_DIR=/srv/dashboard
USER nobody
CMD ["gate_server"]
