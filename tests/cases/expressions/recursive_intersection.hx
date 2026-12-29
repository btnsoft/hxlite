class Element {
	public var node:INode & {};
	public var other:{f:INode & {z:Int}};
	public function new() {}
}
typedef INode = {
	var ?inner:INode & {};
	var ?n:Int;
}
class Main {
	static var top:INode & {};
	static function main() {
		var e = new Element();
		e.node = {n: 1, inner: {n: 2}};
		e.other = {f: {z: 3, inner: e.node}};
		trace(e.node.inner.n, e.other.f.inner.n, e.other.f.z, top);
	}
}
