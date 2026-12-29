package haxe.ds;

class List<T> {
	private var h:ListNode<T>;
	private var q:ListNode<T>;

	public var length(default, null):Int;

	public function new() length = 0;
	public function add(item:T):Void {
		var n = new ListNode(item, null);
		if (h == null) h = n; else q.next = n;
		q = n;
		length++;
	}
	public function push(item:T):Void {
		h = new ListNode(item, h);
		if (q == null) q = h;
		length++;
	}
	public function first():Null<T> return h == null ? null : h.item;
	public function last():Null<T> return q == null ? null : q.item;
	public function pop():Null<T> {
		if (h == null) return null;
		var x = h.item;
		h = h.next;
		if (h == null) q = null;
		length--;
		return x;
	}
	public function isEmpty():Bool return h == null;
	public function clear():Void {
		h = q = null;
		length = 0;
	}
	public function remove(v:T):Bool {
		var prev:ListNode<T> = null, n = h;
		while (n != null) {
			if (n.item == v) {
				if (prev == null) h = n.next; else prev.next = n.next;
				if (q == n) q = prev;
				length--;
				return true;
			}
			prev = n;
			n = n.next;
		}
		return false;
	}
	public inline function iterator():ListIterator<T> return new ListIterator<T>(h);
	@:pure @:runtime public inline function keyValueIterator():ListKeyValueIterator<T> return new ListKeyValueIterator(h);
	public function toString():String return "{" + renderItems(h, ", ") + "}";
	public function join(sep:String):String return renderItems(h, sep);
	public function filter(f:T->Bool):List<T> {
		var out = new List<T>();
		for (x in this) if (f(x)) out.add(x);
		return out;
	}
	public function map<X>(f:T->X):List<X> {
		var out = new List<X>();
		for (x in this) out.add(f(x));
		return out;
	}
}

private function renderItems<T>(node:ListNode<T>, sep:String):String {
	var text = new StringBuf();
	while (node != null) {
		text.add(node.item);
		node = node.next;
		if (node != null) text.add(sep);
	}
	return text.toString();
}

class ListNode<T> {
	public var item:T;
	public var next:ListNode<T>;

	public function new(item:T, next:ListNode<T>) {
		this.item = item;
		this.next = next;
	}
}

private class ListIterator<T> {
	var head:ListNode<T>;

	public function new(head:ListNode<T>) this.head = head;
	public function hasNext():Bool return head != null;
	public function next():T {
		var v = head.item;
		head = head.next;
		return v;
	}
}

private class ListKeyValueIterator<T> {
	var index = 0;
	var head:ListNode<T>;

	public function new(head:ListNode<T>) this.head = head;
	public function hasNext():Bool return head != null;
	public function next():{key:Int, value:T} {
		var v = head.item;
		head = head.next;
		return {value: v, key: index++};
	}
}
