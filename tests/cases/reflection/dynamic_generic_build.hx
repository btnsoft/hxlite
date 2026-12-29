@:genericBuild(Pick.any()) class Any1<T> {}
@:genericBuild(Pick.text()) class Text<T> {}
class Main {
	static function main() {
		var d = Any1;
		var s = Text;
		Sys.println(d);
		Sys.println(s.fromCharCode(72));
	}
}
