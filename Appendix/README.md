# Appendix: Machine Learning Foundations for Embedded Anomaly Detection

This folder supports the appendix of *Embedded TinyML in Action*. The appendix explains the machine learning ideas the book relies on, using the greenhouse monitor of Chapters 4 to 12 as its example. It runs no new experiments: `make_figures.py` uses the Chapter 5 dataset, INT8 model and detectors to

- draw the Chapter 5 autoencoder (`figures/autoencoder.png`)
- plot its reconstruction errors on normal and anomalous test windows against its threshold (`figures/score_distribution.png`)
- count the window-level confusion matrix of the deployed monitor (INT8 autoencoder OR range threshold, two-window confirmation) and its precision, recall and F1 (`results/appendix_metrics.json`)

## Reproduce

Run Chapter 5 first, so that its dataset and model exist, then:

```bash
python make_figures.py
```
