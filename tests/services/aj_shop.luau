local shop=vise.shop
assert(type(shop.is_available())=="boolean")
assert(shop.observed_count()==#shop.observed_collections())
assert(not shop.add_item(0))
assert(not shop.add_item("item", {filter_mask=512}))
assert(not shop.remove_item(0))
assert(shop.clear())
