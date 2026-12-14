# UIAPduino + OLED Sketches

UIAPduino Pro Micro CH32V003 と、秋月電子の0.96インチOLED（g112031、128×64、I2C）で動くスケッチ集です。

note「初心者の電子工作を淡々と書き綴るNOTE」（ProtoBench）で紹介しています。
https://note.com/proto_bench

## 注意

画面とコマ数の目安は、パソコン上のシミュレータで確認した結果です。実機では未検証です。

## 配線

| OLED | UIAPduino |
|---|---|
| SDA | ピン3（PC1） |
| SCL | ピン4（PC2） |
| VCC | 3V3 |
| GND | GND |

I2Cアドレスは 0x3C です。

## 書き込み

Arduino IDEで UIAPduino Pro Micro CH32V003 のボードを選び、コアはv1.2.0以降を使ってください。軽量I2CのWireminを使うためです。Wire.hとは同時には使えません。

## サイバーパンク風 疑似UI（81パターン）

1周約19秒で4つの場面が切り替わります。グリッチと走査線が全場面にかかります。

調整項目：SPEED（進む速さ）、T_…（場面の長さ）、OLED_ADDR、表示の向き、I2C_HZ（標準400000UL、速くしたいときは800000UL）。
