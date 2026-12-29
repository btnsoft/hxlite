class Main {
  static function f(s:String) return switch s {
    case "a" | "b" | "c" | "d" | "e" | "f" | "g" | "h" | "i" | "j" | "k" | "l" | "m" | "n" | "o" | "p" | "q" | "r" | "s" | "t" | "u" | "v" | "w" | "x" | "y" | "z" | "aa" | "bb" | "cc" | "dd" | "ee" | "ff" | "gg" | "hh" | "ii" | "jj" | "kk" | "ll" | "mm" | "nn": 1;
    case _: 0;
  }
  static function main() trace(f("c"), f("?"));
}
