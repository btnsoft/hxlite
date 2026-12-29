@:generic @:autoBuild(Log.seen()) class Pair<T> {}
@:autoBuild(Log.seen()) class Plain<T> {}
class OfInt extends Pair<Int> {}
class OfParam<T> extends Pair<T> {}
class OfPlain extends Plain<Int> {}

class Main {
	static function main() {
		trace(Log.show());
	}
}
