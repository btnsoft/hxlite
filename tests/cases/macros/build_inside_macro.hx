@:build(Main.nothing())
class Other {}

class Main {
	static function main() {}

	#if macro
	static function nothing()
		return [];
	#end
}
