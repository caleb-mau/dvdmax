import importlib.machinery
import importlib.util
import pathlib
import struct
import tempfile
import unittest
from unittest.mock import patch
loader=importlib.machinery.SourceFileLoader("dvdmax",str(pathlib.Path(__file__).with_name("dvdmax")))
spec=importlib.util.spec_from_loader(loader.name,loader)
d=importlib.util.module_from_spec(spec)
loader.exec_module(d)
class Tests(unittest.TestCase):
    def test_ntsc_wide(self):
        self.assertEqual(d.target({"width":720,"height":480,"sample_aspect_ratio":"32:27"},d.bounds("8k")),(7680,4320))
    def test_four_three(self):
        self.assertEqual(d.target({"width":720,"height":480,"sample_aspect_ratio":"8:9"},d.bounds("4k")),(2880,2160))
    def test_pal(self):
        self.assertEqual(d.square({"width":720,"height":576,"sample_aspect_ratio":"64:45"}),(1024,576))
    def test_bad_size(self):
        for x in ["9k","3841x2160","99999x10000","0x0"]:
            with self.assertRaises(d.Error):d.bounds(x)
    def test_dvd_folder_variants(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=pathlib.Path(tmp)/"MY_DVD"; root.mkdir()
            folder=root/"Video_TS"; folder.mkdir()
            ifo=folder/"video_ts.ifo"; ifo.touch(); (folder/"VTS_01_1.VOB").touch()
            for path in (root,folder,ifo):
                p,is_dvd,f,name=d.source(path)
                self.assertTrue(is_dvd);self.assertEqual(f,ifo);self.assertEqual(name,"MY_DVD")
            loose=pathlib.Path(tmp)/"Backup";loose.mkdir()
            (loose/"VIDEO_TS.IFO").touch();(loose/"VTS_01_1.VOB").touch()
            self.assertEqual(d.source(loose)[0],loose)
    def test_incomplete_dvd(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(d.Error):d.source(tmp)
    def test_iso_and_vob(self):
        with tempfile.TemporaryDirectory() as tmp:
            iso=pathlib.Path(tmp)/"disc.iso";iso.touch()
            vob=pathlib.Path(tmp)/"clip.vob";vob.touch()
            self.assertTrue(d.source(iso)[1]);self.assertFalse(d.source(vob)[1])
    def test_ifo_title_count(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=pathlib.Path(tmp)/"VIDEO_TS.IFO"; b=bytearray(4096);b[:12]=b"DVDVIDEO-VMG"
            struct.pack_into(">I",b,0xc4,1);struct.pack_into(">H",b,2048,4);p.write_bytes(b)
            self.assertEqual(d.ifo_title_count(p),4)
    def test_menu_validation(self):
        with patch("builtins.input",side_effect=["bad","99","2"]):
            self.assertEqual(d.choose("Test",[("a","A"),("b","B")]),"b")
    def test_wizard_preview_then_full(self):
        import argparse
        a=argparse.Namespace(title=None,size=None,engine=None,download_model=False,deinterlace=None,denoise=None,output=None,overwrite=False,preview=None)
        with tempfile.TemporaryDirectory() as tmp, patch.object(d,"engines",return_value=[("lanczos","CPU")]), patch.object(d,"convert") as convert, patch.object(d.platform,"system",return_value="Linux"),patch("builtins.input",side_effect=["","","",str(pathlib.Path(tmp)/"result.mkv"),"","y"]):
            d.wizard(a,pathlib.Path("/test.mkv"),False,None,"Test")
            self.assertEqual(convert.call_count,2)
            self.assertIn("Preview",str(convert.call_args_list[0].args[2]))
            self.assertEqual(convert.call_args_list[1].args[2].name,"result.mkv")
            self.assertIsNone(a.preview)
    def test_dvd_demux_title(self):
        self.assertEqual(d.dvd_opts("/disc",3,True),["-f","dvdvideo","-title","3","-preindex","1","/disc"])
    def test_restoration(self):
        v={"width":720,"height":480,"sample_aspect_ratio":"8:9"}
        self.assertIn("deint=interlaced",d.filters(v,"auto",False))
        self.assertIn("decimate",d.filters(v,"film",True))
        self.assertIn("hqdn3d",d.filters(v,"bob",True))
if __name__=="__main__":unittest.main()
