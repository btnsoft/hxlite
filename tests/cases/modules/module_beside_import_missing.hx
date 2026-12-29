import other.Tok;
class Main {
	static function take(t:Tok.Nope):String return Std.string(t);
	static function main() Sys.println(take(null));
}
