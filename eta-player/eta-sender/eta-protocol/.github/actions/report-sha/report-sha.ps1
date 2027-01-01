# report-sha.sh for Windows (see action.yml): writes sha=<commit> to GITHUB_OUTPUT. Reads EVENT, PR_HEAD and
# GITHUB_SHA; run it in the checkout. Windows PowerShell 5.1 and pwsh. Tested by tests/report_sha_test.sh.
$ErrorActionPreference = 'Stop'
$head = git rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or -not $head) { [Console]::Error.WriteLine('report-sha: not a git checkout'); exit 1 }
$head = "$head".Trim()
if ($env:EVENT -eq 'pull_request' -and $head -eq $env:GITHUB_SHA) {
  if (-not $env:PR_HEAD) { [Console]::Error.WriteLine('report-sha: pull_request run without pull_request.head.sha'); exit 1 }
  $sha = $env:PR_HEAD   # HEAD is GitHub's merge of the pull request
} else {
  $sha = $head
}
[IO.File]::AppendAllText($env:GITHUB_OUTPUT, "sha=$sha`n")   # UTF-8 without a BOM, on 5.1 as well
