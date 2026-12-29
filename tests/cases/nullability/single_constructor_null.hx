enum E { A; }
class Main {
	static function main() {
		var e:E = null;
		trace(switch e { case A: "A"; });
		trace(e.match(A));
		trace(switch e { case A: 1; case null: 2; });
		var n:Null<E> = null;
		try trace(switch n { case A: 1; }) catch (x) trace(x.message);
	}
}
