local w=vise.weapon
assert(w.registered_count()==0 and not w.is_registered("unused"))
assert(#w.list_registered()==0 and not w.can_register())
assert(not w.register({name="new",template=0}))
assert(not w.register({name=1,template=2,label="a\0b"}))
assert(not w.register({name="item",template="unset",droppable=false}))
assert(not w.register({name=42,template="unknown",icon="art"}))
