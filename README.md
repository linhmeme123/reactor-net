## 1. Lệnh chạy để vào terminal bên trong môi trường Ubuntu
```
docker build -t reactornet-dev .
```
```
docker run -it \
  --name reactornet-dev \
  -p 127.0.0.1:8080:8080 \
  -v "$PWD":/workspace \
  reactornet-dev
```