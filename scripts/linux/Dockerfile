# Linux image for the checks that need no Windows: check-tree.ps1 and the host
# unit tests (build-host.ps1). It builds no driver; that still takes Windows
# and the 98 DDK.
#
# Open Watcom comes from an installed copy, passed as a second build context,
# so nothing is downloaded and the compiler is the one Windows builds use:
#
#   docker build -t velocity9x-host --build-context watcom=C:/WATCOM scripts/linux
#
#   docker run --rm --network none -v C:/everything/velocity9x:/src:ro velocity9x-host
#
# The install must include the Linux tools (binl64) and headers (lh).
FROM mcr.microsoft.com/powershell:7.5-debian-12@sha256:7ab5bd5ca6f95a3351fa0c6a1205237d57048c94542355aab55519a0861a9b25

COPY --from=watcom --chmod=755 binl64 /opt/watcom/binl64
COPY --from=watcom lh /opt/watcom/lh
COPY --from=watcom lib386/linux /opt/watcom/lib386/linux
COPY --from=watcom lib386/*.lib /opt/watcom/lib386/
COPY --from=watcom license.txt /opt/watcom/license.txt
COPY --chmod=755 run-checks.sh /usr/local/bin/v9x-linux-checks

ENV WATCOM=/opt/watcom \
    POWERSHELL_TELEMETRY_OPTOUT=1

# Fixed non-root user; the source is mounted read-only and copied to /work.
RUN useradd --uid 10001 --create-home v9x && install -d -o v9x -g v9x /work
USER 10001:10001
WORKDIR /work

CMD ["v9x-linux-checks"]
