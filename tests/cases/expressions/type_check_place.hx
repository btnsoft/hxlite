enum E { A; B; }
class Main {
	static function main() {
		trace(switch ( A : E ) { case A: 1; });
	}
}
