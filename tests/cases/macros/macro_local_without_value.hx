class Main {
  macro static function m() {
    var s:String;
    for (x in [1, 2]) if (x == 2) s = "ok";
    return macro $v{s};
  }
  static function main() trace(m());
}
