@:build(Builder.keep())
class Main {
	static function first(...items) return (items[0] : Int);
	static function main() {
		trace(first("wrong"));
	}
}
