class Lambda {
	public static function array<A>(it:Iterable<A>):Array<A> return [for (x in it) x];
	public static function list<A>(it:Iterable<A>):List<A> {
		var l = new List<A>();
		for (x in it) l.add(x);
		return l;
	}
	public static inline function map<A, B>(it:Iterable<A>, f:(item:A) -> B):Array<B> return [for (x in it) f(x)];
	public static inline function mapi<A, B>(it:Iterable<A>, f:(index:Int, item:A) -> B):Array<B> {
		var i = 0;
		return [for (x in it) f(i++, x)];
	}
	public static inline function flatten<A>(it:Iterable<Iterable<A>>):Array<A> return [for (e in it) for (x in e) x];
	public static inline function flatMap<A, B>(it:Iterable<A>, f:(item:A) -> Iterable<B>):Array<B> return flatten(map(it, f));
	public static function has<A>(it:Iterable<A>, elt:A):Bool {
		for (x in it) if (x == elt) return true;
		return false;
	}
	public static function exists<A>(it:Iterable<A>, f:(item:A) -> Bool):Bool {
		for (x in it) if (f(x)) return true;
		return false;
	}
	public static function foreach<A>(it:Iterable<A>, f:(item:A) -> Bool):Bool {
		for (x in it) if (!f(x)) return false;
		return true;
	}
	public static function iter<A>(it:Iterable<A>, f:(item:A) -> Void):Void for (x in it) f(x);
	public static function filter<A>(it:Iterable<A>, f:(item:A) -> Bool):Array<A> return [for (x in it) if (f(x)) x];
	public static function fold<A, B>(it:Iterable<A>, f:(item:A, result:B) -> B, first:B):B {
		for (x in it) first = f(x, first);
		return first;
	}
	public static function foldi<A, B>(it:Iterable<A>, f:(item:A, result:B, index:Int) -> B, first:B):B {
		var i = 0;
		for (x in it) first = f(x, first, i++);
		return first;
	}
	public static function count<A>(it:Iterable<A>, ?pred:(item:A) -> Bool):Int {
		var n = 0;
		for (x in it) if (pred == null || pred(x)) n++;
		return n;
	}
	public static function empty<T>(it:Iterable<T>):Bool return !it.iterator().hasNext();
	public static function indexOf<T>(it:Iterable<T>, v:T):Int {
		var i = 0;
		for (x in it) {
			if (x == v) return i;
			i++;
		}
		return -1;
	}
	public static function find<T>(it:Iterable<T>, f:(item:T) -> Bool):Null<T> {
		for (x in it) if (f(x)) return x;
		return null;
	}
	public static function findIndex<T>(it:Iterable<T>, f:(item:T) -> Bool):Int {
		var i = 0;
		for (x in it) {
			if (f(x)) return i;
			i++;
		}
		return -1;
	}
	public static function concat<T>(a:Iterable<T>, b:Iterable<T>):Array<T> {
		var out = [for (x in a) x];
		for (x in b) out.push(x);
		return out;
	}
}
