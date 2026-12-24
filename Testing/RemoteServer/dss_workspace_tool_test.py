#!/usr/bin/env python3
"""
Test of the DSS commands of itksnap-wt against a real DSS server.

The server is given by the environment variable ITKSNAP_DSS_TEST_URL, and the
test is skipped (exit code 77) when it is not set. The server must be version
0.4.0 or later, run on this machine (we register a service from a local git
repository) and run without authentication, so that we are its administrator:

    itksnap-dss-server --server --noauth --cookie-domain ''
    ITKSNAP_DSS_TEST_URL=http://localhost:8080 ctest -R WorkspaceToolDSS

The test registers a provider and a two-stage service with job parameters,
and takes two tickets through it: temporary claims, parameters, stages, retry
and queue position. Everything it creates has a random name, and it deletes
the tickets, the service and the provider when it is done.

Usage: dss_workspace_tool_test.py <itksnap-wt> <test_data_dir> <temp_dir>
"""
import json
import os
import re
import shutil
import subprocess
import sys
import time
import uuid

SERVICE_JSON = {
    "version": "1.0.0",
    "shortdesc": "itksnap-wt test service",
    "longdesc": "A service registered by the itksnap-wt DSS test",
    "url": "https://example.org/itksnap-wt-test",
    "parameters": [
        {"name": "iterations", "type": "integer", "default": 100, "min": 1, "max": 1000},
        {"name": "mode", "type": "choice", "default": "intensity",
         "choices": [{"name": "intensity"}, {"name": "shape"}]},
        {"name": "flip", "type": "boolean", "default": False},
        {"name": "scale", "type": "number", "default": 0.1},
        {"name": "comment", "type": "string", "required": False},
    ],
    "stages": [{"name": "gpu"}, {"name": "cpu"}],
}


class Tool:
    """Runs itksnap-wt and keeps what it printed"""

    def __init__(self, exe, url):
        self.exe = exe
        self.env = dict(os.environ, ITKSNAP_WT_DSS_SERVER=url)

    def run(self, *args, expect=0):
        """Run itksnap-wt -P <args>. 'expect' is the exit code we want, or None for any"""
        cmd = [self.exe, "-P"] + [str(a) for a in args]
        r = subprocess.run(cmd, env=self.env, capture_output=True, text=True, timeout=300)
        print("$ itksnap-wt " + " ".join(cmd[1:]))
        print("".join("    " + line + "\n" for line in (r.stdout + r.stderr).splitlines()), end="")
        if expect is not None and r.returncode != expect:
            raise AssertionError("exit code %d, expected %d" % (r.returncode, expect))
        self.code, self.out, self.err = r.returncode, r.stdout, r.stderr
        return r.stdout

    def last_line(self, *args, **kwargs):
        lines = self.run(*args, **kwargs).strip().splitlines()
        return lines[-1].strip() if lines else ""


def check(condition, message):
    if not condition:
        raise AssertionError(message)
    print("  ok: " + message)


def git(repo, *args):
    subprocess.run(["git", "-C", repo] + list(args), check=True, capture_output=True)


def main():
    url = os.environ.get("ITKSNAP_DSS_TEST_URL")
    if not url:
        print("Skipped: set ITKSNAP_DSS_TEST_URL to the URL of a local DSS server "
              "started with --noauth to run this test")
        return 77
    if "://" not in url:
        url = "http://" + url

    exe, testdata, temp = sys.argv[1:4]
    wt = Tool(exe, url.rstrip("/"))

    uid = uuid.uuid4().hex[:10]
    provider = "wt-test-" + uid
    work = os.path.join(temp, "dss_workspace_tool_test_" + uid)
    os.makedirs(work)

    # A git repository that holds the service
    repo = os.path.join(work, "service")
    os.makedirs(repo)
    with open(os.path.join(repo, "service.json"), "w") as f:
        json.dump(dict(SERVICE_JSON, name="wt-test-svc-" + uid), f)
    subprocess.run(["git", "init", "-q", "-b", "main", repo], check=True)
    git(repo, "config", "user.email", "test@example.com")
    git(repo, "config", "user.name", "Test")
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", "service")

    main_image = os.path.join(testdata, "MRIcrop-orig.gipl.gz")
    seg_image = os.path.join(testdata, "MRIcrop-seg.gipl.gz")
    workspace = ["-layers-set-main", main_image]

    githash, tickets = None, []
    try:
        # ---- Provider, user and service
        wt.run("-dssa-providers-add", provider)
        user = re.search(r"logged in as (\S+)", wt_login_name(url))
        check(user is not None, "the server runs without authentication")
        wt.run("-dssa-providers-users-add", provider, user.group(1))
        githash = wt.last_line("-dssa-providers-services-add", provider, repo, "main")
        check(re.fullmatch(r"[0-9a-f]{40}", githash) is not None, "service registered as " + githash)

        detail = json.loads(wt.run("-dss-services-detail", githash))
        check("parameters" in json.dumps(detail) and "stages" in json.dumps(detail),
              "service detail lists the parameters and the stages")

        # ---- Ticket with parameters
        wt.run(*workspace, "-dss-tickets-create", githash, "bogus=1", expect=255)
        check("bogus" in wt.err, "a parameter that the service does not have is refused")
        wt.run(*workspace, "-dss-tickets-create", githash, "iterations=5000", expect=255)
        check("at most" in wt.err, "a parameter value that is out of range is refused")

        ticket = int(wt.last_line(*workspace, "-dss-tickets-create", githash,
                                  "iterations=250", "mode=shape", "comment=a=b & c%d"))
        tickets.append(ticket)
        params = json.loads(wt.run("-dss-tickets-get-params", ticket))
        check(params == {"iterations": 250, "mode": "shape", "flip": False, "scale": 0.1,
                         "comment": "a=b & c%d"},
              "the ticket has the parameters we set and the defaults of the others")
        check(wt.last_line("-dss-tickets-queue-pos", ticket) == "1", "the ticket is first in the queue")

        # ---- Temporary claim in the first stage
        row = wt.last_line("-dssp-services-available", githash).split()
        check(row[0] == githash and row[2] == "1" and row[3] == "gpu",
              "one ticket is available, in stage gpu")
        wt.run("-dssp-services-claim-temp", githash + ":cpu", provider, "cpu_1", 60, expect=1)
        check(True, "there is nothing to claim in stage cpu")
        row = wt.last_line("-dssp-services-claim-temp", githash + ":gpu", provider, "gpu_1", 60).split()
        check(int(row[0]) == ticket and row[1] == githash and row[3] == "gpu",
              "the ticket is claimed temporarily in stage gpu")
        wt.run("-dssp-services-available", githash, expect=1)
        check(True, "no ticket is available while the claim lasts")

        # ---- Claim for good
        wt.run("-dssp-tickets-claim", ticket, provider, "gpu_2", expect=1)
        check("not claimed" in wt.err, "another instance cannot take the ticket")
        wt.run("-dssp-tickets-claim", ticket, provider, "gpu_1", 60)
        check(True, "the temporary claim is extended")
        wt.run("-dssp-tickets-claim", ticket, provider, "gpu_1")
        check(True, "the temporary claim is made permanent")
        wt.run("-dssp-tickets-claim", ticket, provider, "gpu_1", expect=1)
        check(True, "it cannot be claimed for good twice")

        # ---- Parameters, as the provider sees them
        check(json.loads(wt.run("-dssp-tickets-get-params", ticket)) == params,
              "the provider gets the same parameters")
        check(wt.last_line("-dssp-tickets-get-param", ticket, "iterations") == "250", "integer parameter")
        check(wt.last_line("-dssp-tickets-get-param", ticket, "mode") == "shape", "choice parameter")
        check(wt.last_line("-dssp-tickets-get-param", ticket, "flip") == "false", "boolean parameter")
        check(wt.last_line("-dssp-tickets-get-param", ticket, "scale") == "0.1", "number parameter")
        check(wt.last_line("-dssp-tickets-get-param", ticket, "comment") == "a=b & c%d", "string parameter")
        wt.run("-dssp-tickets-get-param", ticket, "nosuch", expect=1)
        check(True, "a parameter that is not set gives exit code 1")

        # ---- First stage: download the input, upload plain files, finish the stage
        files = wt.run("-dssp-tickets-download", ticket, os.path.join(work, "input")).split()
        check(any(fn.endswith(".itksnap") for fn in files) and all(os.path.exists(fn) for fn in files),
              "the input was downloaded")
        raw = os.path.join(work, "seg_raw.gipl.gz")
        notes = os.path.join(work, "notes.txt")
        shutil.copy(seg_image, raw)
        with open(notes, "w") as f:
            f.write("from the gpu stage\n")
        wt.run("-dssp-tickets-upload-files", ticket, raw, notes)
        wt.run("-dssp-tickets-upload-files", ticket, raw, os.path.join(work, "nosuch.txt"), expect=255)
        check(wt.last_line("-dssp-tickets-stage-done", ticket) == "ready", "the gpu stage is finished")
        wt.run("-dssp-tickets-get-params", ticket, expect=255)
        check(True, "the provider has lost access to the ticket")

        # ---- Second stage: a plain claim gets the ticket and tells us the stage
        row = wt.last_line("-dssp-services-claim", githash, provider, "cpu_1").split()
        check(int(row[0]) == ticket and row[3] == "cpu", "the ticket is claimed in stage cpu")
        stage_dir = os.path.join(work, "from_gpu")
        files = wt.run("-dssp-tickets-download-stage", ticket, "gpu", stage_dir).split()
        check(sorted(os.path.basename(fn) for fn in files) == ["notes.txt", "seg_raw.gipl.gz"],
              "the results of stage gpu were downloaded")
        with open(os.path.join(stage_dir, "seg_raw.gipl.gz"), "rb") as f1, open(seg_image, "rb") as f2:
            check(f1.read() == f2.read(), "and they are the files that were uploaded")
        wt.run("-dssp-tickets-stage-done", ticket, expect=255)
        check(True, "the last stage cannot be finished with -dssp-tickets-stage-done")
        wt.run(*workspace, "-layers-set-seg", os.path.join(stage_dir, "seg_raw.gipl.gz"),
               "-dssp-tickets-upload", ticket)
        wt.run("-dssp-tickets-success", ticket)
        files = wt.run("-dss-tickets-download", ticket, os.path.join(work, "result")).split()
        check(any(fn.endswith(".itksnap") for fn in files), "the user gets the result workspace")

        # ---- Second ticket: fail, retry, and the wait timeout
        ticket2 = int(wt.last_line(*workspace, "-dss-tickets-create", githash))
        tickets.append(ticket2)
        row = wt.last_line("-dssp-services-claim", githash, provider, "gpu_1").split()
        check(int(row[0]) == ticket2 and row[3] == "gpu", "the second ticket is claimed")
        wt.run("-dssp-tickets-fail", ticket2, "failed on purpose")
        wt.run("-dss-tickets-queue-pos", ticket2)
        check(wt.last_line("-dss-tickets-retry", ticket2) == "ready", "the failed ticket is back in the queue")
        check(wt.last_line("-dss-tickets-queue-pos", ticket2) == "1", "and it is first in the queue")

        t0 = time.time()
        wt.run("-dss-tickets-wait", ticket2, 3, expect=255)
        check("Timed out" in wt.out and time.time() - t0 < 30,
              "-dss-tickets-wait gives up after its timeout")

        # ---- A temporary claim that lapses puts the ticket back in the queue
        wt.run("-dssp-services-claim-temp", githash, provider, "gpu_1", 1)
        time.sleep(2.5)
        row = wt.last_line("-dssp-services-available", githash).split()
        check(row[2] == "1", "the ticket is available again after the temporary claim lapsed")
        wt.run("-dssp-tickets-claim", ticket2, provider, "gpu_3")
        check(True, "and a job can still claim it for good")
        wt.run("-dssp-tickets-success", ticket2)

        print("All DSS workspace tool tests passed")
        return 0

    finally:
        # Leave the server as we found it
        for t in tickets:
            wt.run("-dss-tickets-delete", t, expect=None)
        if githash and re.fullmatch(r"[0-9a-f]{40}", githash):
            wt.run("-dssa-providers-services-delete", provider, githash, expect=None)
        wt.run("-dssa-providers-delete", provider, expect=None)
        shutil.rmtree(work, ignore_errors=True)


def wt_login_name(url):
    """Who the server says we are. Without authentication, we are logged in from the start"""
    import urllib.request

    try:
        with urllib.request.urlopen(url.rstrip("/") + "/api/login", timeout=10) as r:
            return r.read().decode()
    except Exception as e:
        return "error: %s" % e


if __name__ == "__main__":
    try:
        sys.exit(main())
    except AssertionError as e:
        print("FAILED: %s" % e)
        sys.exit(1)
