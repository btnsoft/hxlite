package haxe.iterators;

class RestKeyValueIterator<T> {
	final args:haxe.Rest<T>;
	var i = 0;

	public inline function new(args:haxe.Rest<T>) this.args = args;
	public inline function hasNext():Bool return i < args.length;
	public inline function next():{key:Int, value:T} return {key: i, value: args[i++]};
}
