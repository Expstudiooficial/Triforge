"""Verify expanded batch operations through the real stdio MCP transport."""
import json
import subprocess
import sys
p = subprocess.Popen([sys.argv[1],"--full-power"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True)
try:
    seq=0
    def send(method,params=None,notify=False):
        global seq
        seq+=1
        request={"jsonrpc":"2.0","method":method}
        if not notify: request["id"]=seq
        if params is not None: request["params"]=params
        p.stdin.write(json.dumps(request)+"\n")
        p.stdin.flush()
        if notify: return None
        response=json.loads(p.stdout.readline())
        assert response["id"]==seq and "error" not in response
        return response["result"]
    send("initialize",{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"expansion-test","version":"1"}})
    send("notifications/initialized",notify=True)
    names={x["name"] for x in send("tools/list")["tools"]}
    assert len(names)>=154 and {"batch_transform_translate","hierarchy_common_ancestor"}<=names
    def call(name,args,failed=False):
        result=send("tools/call",{"name":name,"arguments":args})
        assert result["isError"]==failed,(name,result)
        if not failed: return json.loads(result["content"][0]["text"])
    ids=[call("entity_create_cube",{"name":f"C{i}","parent":None})["id"] for i in range(3)]
    before=call("scene_statistics",{})
    assert before["entities"]==3
    assert call("batch_transform_translate",{"ids":ids,"delta":[4,2,1]})["updated"]==3
    assert all(call("transform_get_position",{"id":i})==[4,2,1] for i in ids)
    call("batch_transform_scale_by",{"ids":ids,"factor":[0,1,1]},True)
    call("history_undo",{})
    assert all(call("transform_get_position",{"id":i})==[0,0,0] for i in ids)
    assert call("hierarchy_common_ancestor",{"ids":ids}) is None
    print(f"PASS stdio expanded catalog {len(names)}, real batch, rejection and one-step undo")
finally:
    p.stdin.close()
    p.wait(timeout=10)
