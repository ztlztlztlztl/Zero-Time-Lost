ARG PYTHON_IMAGE=python:3.12-slim
FROM ${PYTHON_IMAGE}
WORKDIR /app
COPY server/requirements.txt .
RUN set -eu; for idx in https://mirrors.aliyun.com/pypi/simple https://mirrors.tuna.tsinghua.edu.cn/pypi/web/simple https://pypi.org/simple; do PIP_INDEX_URL="$idx" PIP_DEFAULT_TIMEOUT=30 pip install --no-cache-dir --disable-pip-version-check --prefer-binary --timeout 30 --retries 2 -i "$idx" -r requirements.txt && exit 0; done; exit 1
COPY server/__init__.py server/agent.py server/agent_guide.md server/app.py server/landing.py server/store.py server/jobs.py server/validation.py server/wecom.py server/calendar_engine.py server/record_service.py server/credentials.py server/almanac.py server/holidays_builtin.json server/release.json /app/server/
COPY scripts/mail_worker.py /app/scripts/mail_worker.py
COPY scripts/product-version.txt /app/scripts/product-version.txt
ENV ZTL_DB=/data/ztl.sqlite PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1
CMD ["uvicorn", "server.app:app", "--host", "0.0.0.0", "--port", "8000", "--no-access-log", "--timeout-graceful-shutdown", "20"]
