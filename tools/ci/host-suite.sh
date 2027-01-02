#!/usr/bin/env bash
# Runs the host suite (make test) and keeps its full output in build/host-suite.log.
# On failure it reports the failing targets and the first error lines as workflow
# annotations and in the job summary, then exits with make's own status.
#
# Usage:
#   tools/ci/host-suite.sh                 run make test, then report
#   tools/ci/host-suite.sh --report LOG RC report an existing log (used for local checks)
set -u

report() {
    local log="$1" rc="$2"
    # Escape a line for a workflow command message.
    esc() { local s="$1"; s="${s//%/%25}"; s="${s//$'\r'/%0D}"; s="${s//$'\n'/%0A}"; printf '%s' "$s"; }

    local summary="${GITHUB_STEP_SUMMARY:-/dev/null}"
    {
        echo "### Host suite (make test)"
        echo
        echo "Exit status: \`$rc\`. Full output: artifact \`host-suite-log\` (file \`build/host-suite.log\`)."
        echo
        echo "#### Failing targets"
        echo '```'
    } >> "$summary"

    # Failing make targets, in the order make reports them.
    local targets
    targets="$(grep -E '^make(\[[0-9]+\])?: \*\*\* ' "$log" | grep -v 'Target .* not remade' || true)"
    if [ -n "$targets" ]; then
        printf '%s\n' "$targets" >> "$summary"
        while IFS= read -r line; do
            echo "::error title=Failing make target::$(esc "$line")"
        done <<< "$targets"
    else
        echo "(no make error line found)" >> "$summary"
    fi
    echo '```' >> "$summary"

    # First compiler errors, failed assertions, sanitizer reports and failing Python tests.
    local first
    first="$(grep -n -E 'error:|fatal error:|Assertion|Abort|runtime error|AddressSanitizer|^(FAIL|ERROR): |Traceback|Segmentation fault|Illegal instruction' "$log" | head -n 12 || true)"
    {
        echo
        echo "#### First error lines (line number: text)"
        echo '```'
        if [ -n "$first" ]; then printf '%s\n' "$first"; else echo "(none matched)"; fi
        echo '```'
    } >> "$summary"
    if [ -n "$first" ]; then
        # GitHub keeps only the first few error annotations per step; order is log order.
        local n=0
        while IFS= read -r line; do
            n=$((n + 1)); [ "$n" -gt 6 ] && break
            echo "::error title=First error in host suite::$(esc "$line")"
        done <<< "$first"
    fi
    {
        echo
        echo "#### Last 30 lines"
        echo '```'
        tail -n 30 "$log"
        echo '```'
    } >> "$summary"
}

if [ "${1:-}" = "--report" ]; then
    report "${2:?log}" "${3:?rc}"
    exit 0
fi

mkdir -p build
make test 2>&1 | tee build/host-suite.log
rc=${PIPESTATUS[0]}
if [ "$rc" -ne 0 ]; then
    report build/host-suite.log "$rc"
fi
exit "$rc"
