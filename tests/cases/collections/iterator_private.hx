class List2 {
	public function new() {}
	function iterator() return [1, 2].iterator();
}
class Main {
	static function main() {
		for (i in new List2()) trace(i);
	}
}
