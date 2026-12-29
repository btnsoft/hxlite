enum Kind { Used; Other; }
class Main {
	static function name(k:Kind) return switch k {
		case Used: "used";
		case TOther: "caught";
	}
	static function main() Sys.println(name(Other));
}
