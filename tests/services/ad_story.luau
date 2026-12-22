local s=vise.story
assert(vise.native.resolve("VISE::_FLOW_PASS_NODE")=="0x5649534553544F09")
assert(s.flow_active_node(-1)==nil and s.flow_pass_node(123,5)==nil)
assert(s.run_flow(0)==nil and s.run_flow({})==nil)
assert(s.flow_active_node(2.5)==nil)
