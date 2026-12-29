package haxe.ds;

class GenericCell<T> {
	public var elt:T;
	public var next:GenericCell<T>;

	public function new(elt, next) {
		this.elt = elt;
		this.next = next;
	}
}

class GenericStack<T> {
	public var head:GenericCell<T>;

	public function new() {}
	public inline function add(item:T) head = new GenericCell<T>(item, head);
	public inline function first():Null<T> return head == null ? null : head.elt;
	public function pop():Null<T> {
		var k = head;
		if (k == null) return null;
		head = k.next;
		return k.elt;
	}
	public inline function isEmpty():Bool return head == null;
	public function remove(v:T):Bool {
		var prev:GenericCell<T> = null, l = head;
		while (l != null) {
			if (l.elt == v) {
				if (prev == null) head = l.next else prev.next = l.next;
				return true;
			}
			prev = l;
			l = l.next;
		}
		return false;
	}
	public function iterator():Iterator<T> {
		var l = head;
		return {
			hasNext: () -> l != null,
			next: () -> {
				var k = l;
				l = k.next;
				k.elt;
			}
		};
	}
	public function toString() return "{" + [for (x in this) Std.string(x)].join(",") + "}";
}
