import json
import os
import shutil
import subprocess
import sys
import tempfile


def main():
    compiler = os.path.abspath(
        sys.argv[1] if len(sys.argv) > 1 else "build-cpp/mylangc.exe"
    )
    tmp = tempfile.mkdtemp(prefix="mylang_vis_lsp_")

    try:
        # 1. Module with pub, default-public, and private declarations
        secret_mod = os.path.join(tmp, "secret.myl")
        with open(secret_mod, "w", encoding="utf-8") as f:
            f.write(
                """\
private const HIDDEN_K: int = 7
pub const PUBLIC_K: int = 10

private struct HiddenBox
  val: int
end

pub struct Point
  x: int
  y: int
end

pub enum Color
  Red
  Green
end

private def hidden_add(a: int, b: int) -> int
  return a + b + HIDDEN_K
end

pub def compute(x: int) -> int
  let hb = HiddenBox(x)
  return hidden_add(hb.val, PUBLIC_K)
end
"""
            )

        # Re-exporting barrel module
        barrel_mod = os.path.join(tmp, "barrel.myl")
        with open(barrel_mod, "w", encoding="utf-8") as f:
            f.write('pub import "secret.myl"\n')

        # Valid consumer (uses alias, re-export, selective import, local private)
        ok_main = os.path.join(tmp, "ok_main.myl")
        with open(ok_main, "w", encoding="utf-8") as f:
            f.write(
                """\
import "secret.myl" as sec
import "barrel.myl" as bar
from "secret.myl" import compute as comp, Color

private def local_helper(n: int) -> int
  return n * 2
end

def main() -> int
  let p = sec.Point(3, 4)
  let c = Color.Green
  let r1 = sec.compute(p.x)
  let r2 = bar.compute(p.y)
  let r3 = comp(local_helper(1))
  assert(r1 == 20)
  assert(r2 == 21)
  assert(r3 == 19)
  match c
    case Color.Green:
      print("ok")
    case Color.Red:
      assert(false)
  end
  return 0
end
"""
            )

        res = subprocess.run([compiler, "run", ok_main], capture_output=True, text=True)
        assert res.returncode == 0 and "ok" in res.stdout, (
            f"ok_main failed: {res.stdout} {res.stderr}"
        )
        print("[PASS] valid pub/private + re-export + alias execution")

        # Negative 1: qualified call to private func
        bad1 = os.path.join(tmp, "bad_call.myl")
        with open(bad1, "w", encoding="utf-8") as f:
            f.write(
                'import "secret.myl" as sec\n'
                "def main() -> int\n"
                "  let x = sec.hidden_add(1, 2)\n"
                "  print(x)\n"
                "  return 0\n"
                "end\n"
            )
        r1 = subprocess.run([compiler, "check", bad1], capture_output=True, text=True)
        assert r1.returncode != 0 and (
            "cannot access private symbol 'hidden_add' of module 'sec'"
            in (r1.stderr + r1.stdout)
        ), f"bad1 unexpected: {r1.returncode} {r1.stderr}"
        print("[PASS] blocked qualified private func call")

        # Negative 2: selective import of private func
        bad2 = os.path.join(tmp, "bad_sel.myl")
        with open(bad2, "w", encoding="utf-8") as f:
            f.write(
                'from "secret.myl" import hidden_add\n'
                "def main() -> int\n"
                "  print(hidden_add(1, 2))\n"
                "  return 0\n"
                "end\n"
            )
        r2 = subprocess.run([compiler, "check", bad2], capture_output=True, text=True)
        assert r2.returncode != 0 and "is private" in (r2.stderr + r2.stdout), (
            f"bad2 unexpected: {r2.returncode} {r2.stderr}"
        )
        print("[PASS] blocked selective import of private symbol")

        # Negative 3: private struct in type annotation
        bad3 = os.path.join(tmp, "bad_type.myl")
        with open(bad3, "w", encoding="utf-8") as f:
            f.write(
                'import "secret.myl" as sec\n'
                "def take(b: sec.HiddenBox) -> int\n"
                "  return 0\n"
                "end\n"
                "def main() -> int\n"
                "  return 0\n"
                "end\n"
            )
        r3 = subprocess.run([compiler, "check", bad3], capture_output=True, text=True)
        assert r3.returncode != 0 and (
            "cannot access private symbol 'HiddenBox' of module 'sec'"
            in (r3.stderr + r3.stdout)
        ), f"bad3 unexpected: {r3.returncode} {r3.stderr}"
        print("[PASS] blocked private struct type annotation")

        # Negative 4: private symbol NOT re-exported by `pub import`
        bad4 = os.path.join(tmp, "bad_reexp.myl")
        with open(bad4, "w", encoding="utf-8") as f:
            f.write('from "barrel.myl" import hidden_add\ndef main() -> int\n  return 0\nend\n')
        r4 = subprocess.run([compiler, "check", bad4], capture_output=True, text=True)
        assert r4.returncode != 0, f"bad4 unexpectedly passed: {r4.stdout} {r4.stderr}"
        print("[PASS] pub import does not re-export private symbols")

        # 2. End-to-end LSP tests
        lsp = subprocess.Popen(
            [compiler, "lsp"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )

        def send_msg(obj):
            body = json.dumps(obj).encode("utf-8")
            hdr = f"Content-Length: {len(body)}\r\n\r\n".encode("ascii")
            lsp.stdin.write(hdr + body)
            lsp.stdin.flush()

        def recv_msg():
            headers = {}
            while True:
                line = lsp.stdout.readline()
                if not line:
                    return None
                if line in (b"\r\n", b"\n"):
                    break
                k, v = line.decode("ascii").split(":", 1)
                headers[k.strip().lower()] = v.strip()
            n = int(headers["content-length"])
            data = lsp.stdout.read(n)
            return json.loads(data.decode("utf-8"))

        def request(req_id, method, params):
            send_msg({"jsonrpc": "2.0", "id": req_id, "method": method, "params": params})
            while True:
                m = recv_msg()
                assert m is not None, "LSP closed unexpectedly"
                if m.get("id") == req_id:
                    return m

        uri = "file:///" + ok_main.replace("\\", "/")
        with open(ok_main, "r", encoding="utf-8") as f:
            ok_text = f.read()

        init_resp = request(1, "initialize", {"rootUri": "file:///" + tmp.replace("\\", "/")})
        assert init_resp["result"]["serverInfo"]["version"] == "0.6.0"

        send_msg(
            {
                "jsonrpc": "2.0",
                "method": "textDocument/didOpen",
                "params": {
                    "textDocument": {
                        "uri": uri,
                        "languageId": "mylang",
                        "version": 1,
                        "text": ok_text,
                    }
                },
            }
        )
        diag_msg = recv_msg()
        assert diag_msg["method"] == "textDocument/publishDiagnostics"
        assert diag_msg["params"]["diagnostics"] == [], f"unexpected diags: {diag_msg}"
        print("[PASS] LSP didOpen clean diagnostics")

        # Completion on `sec.`
        comp_resp = request(
            2,
            "textDocument/completion",
            {"textDocument": {"uri": uri}, "position": {"line": 11, "character": 15}},
        )
        labels = [it["label"] for it in comp_resp["result"]]
        assert "compute" in labels and "Point" in labels and "PUBLIC_K" in labels, (
            f"missing public exports: {labels}"
        )
        assert (
            "hidden_add" not in labels
            and "HiddenBox" not in labels
            and "HIDDEN_K" not in labels
        ), f"leaked private symbols: {labels}"
        print("[PASS] LSP alias completion hides private & shows public:", labels)

        # Completion on `bar.` (re-exported module)
        bar_comp = request(
            3,
            "textDocument/completion",
            {"textDocument": {"uri": uri}, "position": {"line": 12, "character": 15}},
        )
        bar_labels = [it["label"] for it in bar_comp["result"]]
        assert "compute" in bar_labels and "hidden_add" not in bar_labels, (
            f"barrel completion mismatch: {bar_labels}"
        )
        print("[PASS] LSP re-export completion works:", bar_labels)

        # Hover on `sec.compute`
        hov1 = request(
            4,
            "textDocument/hover",
            {"textDocument": {"uri": uri}, "position": {"line": 11, "character": 17}},
        )
        assert hov1["result"] and "compute" in hov1["result"]["contents"]["value"], (
            f"hover alias failed: {hov1}"
        )
        print("[PASS] LSP hover on aliased module func")

        # Hover on local `private def local_helper`
        hov2 = request(
            5,
            "textDocument/hover",
            {"textDocument": {"uri": uri}, "position": {"line": 4, "character": 15}},
        )
        assert (
            hov2["result"]
            and "private def local_helper" in hov2["result"]["contents"]["value"]
        ), f"hover private failed: {hov2}"
        print("[PASS] LSP hover shows 'private def'")

        # Hover on selective alias `comp`
        hov3 = request(
            6,
            "textDocument/hover",
            {"textDocument": {"uri": uri}, "position": {"line": 13, "character": 12}},
        )
        assert hov3["result"] and "compute" in hov3["result"]["contents"]["value"], (
            f"hover selective failed: {hov3}"
        )
        print("[PASS] LSP hover on selective alias")

        # Go to definition on `sec.compute`
        def1 = request(
            7,
            "textDocument/definition",
            {"textDocument": {"uri": uri}, "position": {"line": 11, "character": 17}},
        )
        assert def1["result"] and "secret.myl" in def1["result"]["uri"], (
            f"def alias failed: {def1}"
        )
        print("[PASS] LSP definition on aliased module func")

        # Go to definition on struct field `p.x`
        def2 = request(
            8,
            "textDocument/definition",
            {"textDocument": {"uri": uri}, "position": {"line": 11, "character": 25}},
        )
        assert (
            def2["result"]
            and "secret.myl" in def2["result"]["uri"]
            and def2["result"]["range"]["start"]["line"] == 8
        ), f"def field failed: {def2}"
        print("[PASS] LSP definition on struct field p.x")

        # Go to definition on enum variant `Color.Green`
        def3 = request(
            9,
            "textDocument/definition",
            {"textDocument": {"uri": uri}, "position": {"line": 10, "character": 17}},
        )
        assert (
            def3["result"]
            and "secret.myl" in def3["result"]["uri"]
            and def3["result"]["range"]["start"]["line"] == 14
        ), f"def variant failed: {def3}"
        print("[PASS] LSP definition on enum variant Color.Green")

        # SignatureHelp on `sec.compute(`
        sig1 = request(
            10,
            "textDocument/signatureHelp",
            {"textDocument": {"uri": uri}, "position": {"line": 11, "character": 23}},
        )
        assert (
            sig1["result"]
            and "compute" in sig1["result"]["signatures"][0]["label"]
        ), f"sighelp alias failed: {sig1}"
        print("[PASS] LSP signatureHelp on aliased func")

        # DocumentSymbol shows 'private' detail for local_helper
        ds = request(11, "textDocument/documentSymbol", {"textDocument": {"uri": uri}})
        lh = [s for s in ds["result"] if s["name"] == "local_helper"]
        assert lh and "private" in lh[0].get("detail", ""), (
            f"docSymbol private missing: {ds}"
        )
        print("[PASS] LSP documentSymbol shows private detail")

        request(12, "shutdown", {})
        send_msg({"jsonrpc": "2.0", "method": "exit", "params": {}})
        lsp.wait(timeout=5)
        print("ALL VISIBILITY + LSP TESTS PASSED!")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
