"""End-to-end JSON-RPC protocol smoke without external packages."""
import json, subprocess, sys
p=subprocess.Popen([sys.argv[1],"--auto"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
try:
    def send(method, params=None, request_id=1):
        m={"jsonrpc":"2.0","method":method}
        if params is not None: m["params"]=params
        if request_id is not None: m["id"]=request_id
        p.stdin.write(json.dumps(m)+"\n");p.stdin.flush()
        if request_id is not None:
            result=json.loads(p.stdout.readline())
            assert result["id"]==request_id
            return result
    assert "error" in send("tools/list")
    assert send("initialize",{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"test","version":"1"}})["result"]["protocolVersion"]=="2025-11-25"
    send("notifications/initialized",request_id=None)
    listed=send("tools/list")["result"]["tools"]
    assert len(listed)>=80 and len({d["name"] for d in listed})==len(listed)
    def call(name, args):return send("tools/call",{"name":name,"arguments":args})["result"]
    made=call("entity_create_cube",{"name":"Box","parent":None})
    assert not made["isError"]
    i=json.loads(made["content"][0]["text"])["id"]
    assert not call("transform_set_position",{"id":i,"value":[2,1,3]})["isError"]
    assert json.loads(call("transform_get_position",{"id":i})["content"][0]["text"])==[2,1,3]
    assert call("entity_delete_subtree",{"id":i})["isError"]
    assert call("system_shell",{})["isError"]
    assert json.loads(call("scene_export",{})["content"][0]["text"]).startswith("TFSCENE ")
    print(f"PASS MCP subprocess; {len(listed)} advertised editor tools")
finally:
    p.stdin.close()
    p.wait(timeout=10)
    p.stderr.close()
