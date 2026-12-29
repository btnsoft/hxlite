class List2 {
	public function new() {}
	public function iterator(step:Int) return [1, 2].iterator();
}
class Main {
	static function main() {
		for (i in new List2()) trace(i);
	}
}
