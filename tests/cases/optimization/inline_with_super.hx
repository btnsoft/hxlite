class Base {
	public function new() {}
	public function name() return "base";
}
class Main extends Base {
	inline function parent() return super.name();
	static function main() {
		trace(new Main().parent());
	}
}
