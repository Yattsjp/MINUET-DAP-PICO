#include "fb.h"
#include "ui_screens.h"
using namespace ui;
static Status st;
static void bar(){ st.play=st_pause; st.mode=0; st.volume=42; st.vbat_mv=3950; draw_status(st); }
static ListItem L(ListKind k,const char*l,const char*v="",const char*n=""){ListItem r; r.kind=k; r.label=l; r.value=v; r.note=n; return r;}
int main(){ set_push(fb_push); set_theme(0);
 bar(); home_draw(0); fb_save("s_home.ppm");
 // System main
 { std::vector<ListItem> it; it.push_back(L(list_header,"表示")); { ListItem c=L(list_value,"カラー",std::string(theme_name(0)).c_str()); c.swatch=theme_accent(0); it.push_back(c);} it.push_back(L(list_value,"自動消灯","1分"));
   it.push_back(L(list_header,"スペクトラム（再生画面でL→）")); for(int i=0;i<3;i++){ ListItem c=L(list_check,spectrum_style_name(i)); c.checked=true; it.push_back(c);} 
   bar(); list_draw(it,1,0,"R↑↓選択 R←→変更 L←戻る"); fb_save("s_sys1.ppm"); }
 // System audio
 { std::vector<ListItem> it; it.push_back(L(list_header,"音声")); it.push_back(L(list_value,"音量調整","DAC")); it.push_back(L(list_value,"アップサンプリング","2倍","出力 88.2/96kHz　CPU負荷：中　変更時は一瞬途切れます")); it.push_back(L(list_value,"フィルタ","シャープ","直線位相・急峻な標準型　20kHzまで平坦")); it.push_back(L(list_value,"音質調整","EQ オン"));
   it.push_back(L(list_header,"ハードウェア（再起動で反映）")); it.push_back(L(list_value,"ボード","自動")); it.push_back(L(list_value,"クロック","自動"));
   bar(); list_draw(it,2,0,"R↑↓選択 R←→変更 L←戻る"); fb_save("s_sys2.ppm"); }
 // System audio, I2C DAC: not supported
 { std::vector<ListItem> it; it.push_back(L(list_header,"音声")); it.push_back(L(list_value,"音量調整","DAC")); it.push_back(L(list_info,"アップサンプリング","非対応","このDAC(I2C制御)では使えません")); it.push_back(L(list_value,"音質調整","EQ オン"));
   it.push_back(L(list_header,"ハードウェア（再起動で反映）")); it.push_back(L(list_value,"ボード","自動")); it.push_back(L(list_value,"クロック","自動"));
   bar(); list_draw(it,2,0,"R↑↓選択 R←→変更 L←戻る"); fb_save("s_sys3.ppm"); }
 // sound page
 { std::vector<ListItem> it; ListItem h=L(list_header,"音質調整"); h.note="48kHzまでの曲に効きます　使用中はアップサンプリング停止"; it.push_back(h); it.push_back(L(list_info,"CPU負荷（目安）","約17%"));
   it.push_back(L(list_header,"クロスフィード（ヘッドホン）")); it.push_back(L(list_value,"強さ","中","左右の音を少し混ぜて　頭の中の定位をやわらげます　スピーカーでは不要です"));
   it.push_back(L(list_header,"ラウドネス補正")); it.push_back(L(list_value,"効き","弱","小音量で低音・高音を補います　音量85未満で効き始めます")); it.push_back(L(list_header,"イコライザー"));
   bar(); list_draw(it,3,0,"R↑↓選択 R←→変更 L←戻る"); fb_save("s_eq.ppm"); }
 // quick menu
 { std::vector<ListItem> it; it.push_back(L(list_header,"クイックメニュー")); auto row=[&](Icon ic,const char*v,const char*n=""){ListItem r; r.kind=list_value; r.icon=ic; r.value=v; r.note=n; it.push_back(r);};
   row(icon_repeat,"フォルダリピート"); row(icon_shuffle,"シャッフル オフ"); row(icon_sun,"明るさ 4 / 5"); row(icon_sliders,"Linear phase fast"); row(icon_sliders,"EQ オン"); row(icon_sliders,"クロスフィード 中","ヘッドホン用 左右を少し混ぜる");
   bar(); list_draw(it,6,0,"R←→変更 R押す/L←閉じる"); fb_save("s_qm.ppm"); }
 // DAC menu
 { std::vector<MenuItem> m={{"Digital filter","Linear phase fast",""},{"I2S clock","Slave","Master：DACがBCK・LRCKを作る。鳴らないときはSlaveに戻す"},{"Clock mode","ASYNC (DPLL)","ASYNC：DPLLで揺れを吸収／SYNC：MCLKで直接変換"},{"DPLL bandwidth","4 (default)","小さいほど揺れを除く（ASYNC時）。途切れたら数字を上げる"},{"THD C2","+0",""},{"THD C3","+0",""}};
   bar(); dac_menu_draw("ES9039SPRO", m, 2, "R↑↓選択 R←→変更 L←戻る"); fb_save("s_dac.ppm"); }
 // save dialogs
 bar(); home_draw(4); dialog_draw(icon_sd,"保存しました",col::accent); fb_save("s_saved.ppm");
 bar(); home_draw(4); dialog_draw(icon_sd,"停止中に保存",col::amber); fb_save("s_later.ppm");
}
