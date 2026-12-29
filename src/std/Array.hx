extern class Array<T> {
	var length(default, null):Int;
	function new():Void;
	function concat(a:Array<T>):Array<T>;
	function join(sep:String):String;
	function pop():Null<T>;
	function push(x:T):Int;
	function reverse():Void;
	function shift():Null<T>;
	function slice(pos:Int, ?end:Int):Array<T>;
	/* A heap with three children per node, so equal elements may change places. */
	function sort(f:T->T->Int):Void {
		var n = length;
		var top = Std.int((n + 1) / 3);
		while (--top >= 0) {
			var e = this[top], at = top;
			while (true) {
				var son = largestSon(f, at, n);
				if (son < 0 || f(this[son], e) <= 0) break;
				this[at] = this[son];
				at = son;
			}
			this[at] = e;
		}
		while (--n >= 2) {
			var e = this[n];
			this[n] = this[0];
			/* move the hole to a leaf, then let the element climb from there */
			var at = 0, son;
			while ((son = largestSon(f, at, n)) >= 0) {
				this[at] = this[son];
				at = son;
			}
			while (at > 0) {
				var up = Std.int((at - 1) / 3);
				if (f(this[up], e) >= 0) break;
				this[at] = this[up];
				at = up;
			}
			this[at] = e;
		}
		if (length > 1) {
			var e = this[1];
			this[1] = this[0];
			this[0] = e;
		}
	}
	private function largestSon(f:T->T->Int, at:Int, n:Int):Int {
		var first = 3 * at + 1;
		if (first >= n) return -1;
		var best = first;
		if (first + 1 < n && f(this[first], this[first + 1]) < 0) best = first + 1;
		if (first + 2 < n && f(this[best], this[first + 2]) < 0) best = first + 2;
		return best;
	}
	function splice(pos:Int, len:Int):Array<T>;
	function toString():String;
	function unshift(x:T):Void;
	function insert(pos:Int, x:T):Void;
	function remove(x:T):Bool;
	@:pure function contains(x:T):Bool;
	function indexOf(x:T, ?fromIndex:Int):Int;
	function lastIndexOf(x:T, ?fromIndex:Int):Int;
	function copy():Array<T>;
	@:runtime inline function iterator():haxe.iterators.ArrayIterator<T> {
		return new haxe.iterators.ArrayIterator(this);
	}
	/* A runtime lookup returns a snapshot. Typed calls keep a live ArrayIterator. */
	@:native("iterator") private function snapshotIterator():Iterator<T> {
		var data = this.copy(), at = 0;
		return {hasNext: () -> at < data.length, next: () -> at < data.length ? data[at++] : null};
	}
	@:runtime inline function keyValueIterator():haxe.iterators.ArrayKeyValueIterator<T> {
		return new haxe.iterators.ArrayKeyValueIterator(this);
	}
	@:runtime inline function map<S>(f:T->S):Array<S> {
		var out:Array<S> = [];
		for (x in this) out.push(f(x));
		return out;
	}
	function filter(f:T->Bool):Array<T> {
		var out:Array<T> = [];
		for (x in this) if (f(x)) out.push(x);
		return out;
	}
	function resize(len:Int):Void;
}
