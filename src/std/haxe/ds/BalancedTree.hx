package haxe.ds;

import haxe.Constraints.IMap;

/** Ordered map kept balanced by subtree height. */
class BalancedTree<K, V> implements IMap<K, V> {
	var root:TreeNode<K, V>;

	public function new() {}
	public function set(key:K, value:V):Void root = insert(key, value, root);
	public function get(key:K):Null<V> {
		var n = find(key);
		return n == null ? null : n.value;
	}
	public function exists(key:K):Bool return find(key) != null;
	public function remove(key:K):Bool {
		if (find(key) == null) return false;
		root = delete(key, root);
		return true;
	}
	public function iterator():Iterator<V> {
		var out:Array<V> = [];
		walk(root, n -> out.push(n.value));
		return out.iterator();
	}
	public function keyValueIterator():KeyValueIterator<K, V> return new haxe.iterators.MapKeyValueIterator(this);
	public function keys():Iterator<K> {
		var out:Array<K> = [];
		walk(root, n -> out.push(n.key));
		return out.iterator();
	}
	public function copy():BalancedTree<K, V> {
		var c = new BalancedTree<K, V>();
		c.root = root;
		return c;
	}
	public function toString():String {
		var parts:Array<String> = [];
		walk(root, n -> parts.push(n.key + " => " + n.value));
		return "[" + parts.join(", ") + "]";
	}
	public function clear():Void root = null;

	function compare(a:K, b:K):Int return Reflect.compare(a, b);

	function find(key:K):TreeNode<K, V> {
		var n = root;
		while (n != null) {
			var c = compare(key, n.key);
			if (c == 0) return n;
			n = c < 0 ? n.left : n.right;
		}
		return null;
	}
	function insert(k:K, v:V, n:TreeNode<K, V>):TreeNode<K, V> {
		if (n == null) return new TreeNode(null, k, v, null);
		var c = compare(k, n.key);
		if (c == 0) return new TreeNode(n.left, k, v, n.right);
		return c < 0 ? balance(insert(k, v, n.left), n.key, n.value, n.right) : balance(n.left, n.key, n.value, insert(k, v, n.right));
	}
	function delete(k:K, n:TreeNode<K, V>):TreeNode<K, V> {
		if (n == null) return null;
		var c = compare(k, n.key);
		if (c < 0) return balance(delete(k, n.left), n.key, n.value, n.right);
		if (c > 0) return balance(n.left, n.key, n.value, delete(k, n.right));
		if (n.left == null) return n.right;
		if (n.right == null) return n.left;
		var m = n.right;
		while (m.left != null) m = m.left;
		return balance(n.left, m.key, m.value, delete(m.key, n.right));
	}
	static function height<K, V>(n:TreeNode<K, V>):Int return n == null ? 0 : n.height;
	static function balance<K, V>(l:TreeNode<K, V>, k:K, v:V, r:TreeNode<K, V>):TreeNode<K, V> {
		var a = height(l), b = height(r);
		if (a > b + 2) {
			if (height(l.left) >= height(l.right)) return new TreeNode(l.left, l.key, l.value, new TreeNode(l.right, k, v, r));
			var m = l.right;
			return new TreeNode(new TreeNode(l.left, l.key, l.value, m.left), m.key, m.value, new TreeNode(m.right, k, v, r));
		}
		if (b > a + 2) {
			if (height(r.right) > height(r.left)) return new TreeNode(new TreeNode(l, k, v, r.left), r.key, r.value, r.right);
			var m = r.left;
			return new TreeNode(new TreeNode(l, k, v, m.left), m.key, m.value, new TreeNode(m.right, r.key, r.value, r.right));
		}
		return new TreeNode(l, k, v, r);
	}
	static function walk<K, V>(n:TreeNode<K, V>, f:TreeNode<K, V>->Void):Void {
		if (n == null) return;
		walk(n.left, f);
		f(n);
		walk(n.right, f);
	}
}

class TreeNode<K, V> {
	public var left:TreeNode<K, V>;
	public var right:TreeNode<K, V>;
	public var key:K;
	public var value:V;
	public var height(get, never):Int;
	var _height:Int;

	public function new(l:TreeNode<K, V>, k:K, v:V, r:TreeNode<K, V>) {
		left = l;
		key = k;
		value = v;
		right = r;
		var a = l == null ? 0 : l.height, b = r == null ? 0 : r.height;
		_height = (a > b ? a : b) + 1;
	}
	inline function get_height():Int return _height;
}
