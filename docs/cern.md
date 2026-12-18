# Dimuon demonstration

McCauley, Thomas (2014). *Dimuon event information derived from the Run2010B public Mu dataset*. CERN Open Data Portal. [Record 700](https://opendata.cern.ch/record/700), [DOI 10.7483/OPENDATA.CMS.CB8H.MFFA](https://doi.org/10.7483/OPENDATA.CMS.CB8H.MFFA). The educational selection differs from a full CMS physics analysis. The data are CC0. No endorsement is implied.

```sh
python scripts/cern_demo.py --bin build/release/particledb --fixture --out work/fixture
python scripts/cern_demo.py --bin build/release/particledb --download --out work/cern
python scripts/cern_demo.py --bin build/release/particledb --input work/cern/MuRun2010B.csv --out work/cern-local
```

Download is explicit. If the API changes, open the record and save just MuRun2010B.csv, then supply its path with --input. The underscored files repeat subsets of the main file. The script checks the published checksum on download, prints the original header, selects the trimmed M field, assigns 1-based event IDs and counts invalid masses by cause. The saved clean CSV uses NULL for those cases. Both views are checked against a separate COUNT and an independent DuckDB histogram over typed masses. Missing bins are displayed at zero. Exactly 110 GeV is included in key 110.

The [local report](results/cern/report.json) records the download time, source SHA-256, Adler-32 and 100,000 finite masses. The [70–110 GeV table](results/cern/histogram.csv) contains 573 events. The two most populated bins start at 89 and 92 GeV, each with 48 events. A concentration around 91 GeV is consistent with the [Z boson decaying to a muon pair](https://home.cern/lhcb-weighs-z/). The binning and sample selection matter. This histogram cannot establish the particle mass or significance. The [wider view](results/cern/wide.png) shows all 100,000 events. A [separate synthetic case](results/fixture/report.json) includes missing, nonnumeric, nonfinite and endpoint values.

![Measured dimuon histogram](results/cern/histogram.png)
