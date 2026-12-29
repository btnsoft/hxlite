package haxe.iterators;

class RestIterator<T> {
	final args:haxe.Rest<T>;
	var i = 0;

	public inline function new(args:haxe.Rest<T>) this.args = args;
	public inline function hasNext():Bool return i < args.length;
	public inline function next():T return args[i++];
}
