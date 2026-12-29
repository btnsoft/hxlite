package haxe.atomic;

#if !(target.atomics || core_api)
#error "This target does not support atomic operations."
#end
