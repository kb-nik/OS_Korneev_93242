FROM python:3.12-slim

WORKDIR /app
RUN pip install --no-cache-dir redis==5.2.1
COPY service.py .
ENTRYPOINT ["python", "-u", "/app/service.py"]
